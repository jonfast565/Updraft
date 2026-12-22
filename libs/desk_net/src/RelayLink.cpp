#include "updraft/desk_net/RelayLink.h"

#include "SystemTrust.h"
#include "updraft/base/Url.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

#include <atomic>
#include <deque>
#include <iterator>
#include <mutex>
#include <thread>

namespace updraft::desk_net {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace websocket = beast::websocket;
using tcp = asio::ip::tcp;
using boost::system::error_code;

namespace {

struct Target {
    bool tls = false;
    std::string host, port, path, hostHeader;

    static std::optional<Target> of(const RelayLink::Options &o)
    {
        const auto u = base::Url::parse(o.url);
        if (!u || (u->scheme() != "wss" && u->scheme() != "ws")) return std::nullopt;
        Target t;
        t.tls = u->scheme() == "wss";
        t.host = u->host();
        t.port = std::to_string(u->port() > 0 ? u->port() : t.tls ? 443 : 80);
        t.hostHeader = t.host + ":" + t.port;
        if (t.host.size() > 2 && t.host.front() == '[') t.host = t.host.substr(1, t.host.size() - 2);
        t.path = u->path() == "/" ? std::string() : u->path();
        t.path += "/v1/desk/" + o.session + (o.role == RelayLink::Role::Agent ? "/agent" : "/viewer");
        return t;
    }
};

} // namespace

// The connection without its stream's type: a thread, its loop, and what is waiting to be sent.
class RelayLink::Impl {
public:
    virtual ~Impl() = default;

    void open(Events events)
    {
        m_events = std::move(events);
        m_thread = std::thread([this] {
            connect();
            m_io.run();
        });
    }
    // Messages leave in the order of the calls, whatever their threads: a sealed record is only good right after the one
    // before it. asio's own queue does not promise that, as what its thread posts waits apart from what others post.
    void send(std::string message)
    {
        {
            const std::lock_guard lock(m_lock);
            m_queued += message.size();
            m_new.push_back(std::move(message));
        }
        asio::post(m_io, [this] { takeNew(); });
    }
    std::size_t queued() const { return m_queued; }

    void close()
    {
        m_silent = true;
        asio::post(m_io, [this] {
            m_closing = true;
            m_limit.expires_after(std::chrono::seconds(1));   // for what is queued and the goodbye
            m_limit.async_wait([this](error_code e) { if (!e) m_io.stop(); });
            takeNew();
            if (m_out.empty() || m_over) sayGoodbye();
        });
        if (m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id()) m_thread.join();
    }

protected:
    virtual void connect() = 0;
    virtual void write() = 0;
    virtual void sayGoodbye() = 0;

    void opened()
    {
        m_open = true;
        if (m_events.opened && !m_silent) m_events.opened();
        if (!m_out.empty()) write();
        else if (m_closing) sayGoodbye();
    }
    void received(std::string m) { if (m_events.received && !m_silent) m_events.received(std::move(m)); }
    void wrote()
    {
        m_queued -= m_out.front().size();
        m_out.pop_front();
        if (!m_out.empty()) write();
        else if (m_closing) sayGoodbye();
    }
    void over(const std::string &reason)
    {
        if (std::exchange(m_over, true)) return;
        m_open = false;
        if (m_closing) m_io.stop();
        if (m_events.closed && !m_silent) m_events.closed(reason);
    }

    asio::io_context m_io{1};
    asio::steady_timer m_limit{m_io};
    std::deque<std::string> m_out;
    bool m_open = false, m_closing = false, m_over = false;

private:
    void takeNew()
    {
        const bool idle = m_out.empty();
        {
            const std::lock_guard lock(m_lock);
            if (m_over) return m_new.clear();
            std::move(m_new.begin(), m_new.end(), std::back_inserter(m_out));
            m_new.clear();
        }
        if (idle && !m_out.empty()) write();
    }

    Events m_events;
    std::mutex m_lock;
    std::deque<std::string> m_new;   // sent and not yet seen by the loop
    std::atomic<std::size_t> m_queued{0};
    std::atomic<bool> m_silent{false};
    std::thread m_thread;
};

namespace {

template <class Stream> class Socket final : public RelayLink::Impl {
public:
    template <class... A> Socket(RelayLink::Options o, Target t, std::unique_ptr<asio::ssl::context> tls, A &&...a)
        : m_opt(std::move(o)), m_target(std::move(t)), m_tls(std::move(tls)), m_resolver(m_io), m_ws(m_io, std::forward<A>(a)...) {}

private:
    static constexpr bool kTls = !std::is_same_v<Stream, beast::tcp_stream>;

    void connect() override
    {
        m_resolver.async_resolve(m_target.host, m_target.port, [this](error_code e, const tcp::resolver::results_type &r) {
            if (e) return over("unreachable");
            beast::get_lowest_layer(m_ws).expires_after(std::chrono::seconds(20));
            beast::get_lowest_layer(m_ws).async_connect(r, [this](error_code failed, const tcp::endpoint &) {
                if (failed) return over("unreachable");
                beast::get_lowest_layer(m_ws).socket().set_option(tcp::no_delay(true), failed);
                secure();
            });
        });
    }
    void secure()
    {
        if constexpr (kTls) {
            SSL_set_tlsext_host_name(m_ws.next_layer().native_handle(), m_target.host.c_str());
            m_ws.next_layer().async_handshake(asio::ssl::stream_base::client, [this](error_code e) { return e ? over("tls") : upgrade(); });
        } else {
            upgrade();
        }
    }
    void upgrade()
    {
        beast::get_lowest_layer(m_ws).expires_never();   // the WebSocket has its own timeouts
        m_ws.set_option(websocket::stream_base::timeout{std::chrono::seconds(15), std::chrono::seconds(20), true});
        m_ws.set_option(websocket::stream_base::decorator([this](websocket::request_type &r) {
            r.set(beast::http::field::authorization, "Bearer " + m_opt.ticket);
            r.set(beast::http::field::user_agent, "Updraft");
        }));
        m_ws.read_message_max(512 * 1024);
        m_ws.write_buffer_bytes(256 * 1024);
        m_ws.binary(true);
        m_ws.auto_fragment(false);
        m_ws.async_handshake(m_answer, m_target.hostHeader, m_target.path, [this](error_code e) {
            if (e) return over(m_answer.result_int() == 409 ? "taken" : m_answer.result_int() >= 400 ? "refused" : "disconnected");
            opened();
            read();
        });
    }
    void read()
    {
        m_ws.async_read(m_buffer, [this](error_code e, std::size_t) {
            if (e) return over("disconnected");
            std::string m = beast::buffers_to_string(m_buffer.data());
            m_buffer.consume(m_buffer.size());
            received(std::move(m));
            read();
        });
    }
    void write() override
    {
        if (!m_open || m_out.empty()) return;
        m_ws.async_write(asio::buffer(m_out.front()), [this](error_code e, std::size_t) { return e ? over("disconnected") : wrote(); });
    }
    void sayGoodbye() override
    {
        if (!m_open) return m_io.stop();
        m_open = false;
        m_ws.async_close(websocket::close_code::normal, [this](error_code) { m_io.stop(); });
    }

    RelayLink::Options m_opt;
    Target m_target;
    std::unique_ptr<asio::ssl::context> m_tls;
    tcp::resolver m_resolver;
    websocket::stream<Stream> m_ws;
    websocket::response_type m_answer;
    beast::flat_buffer m_buffer;
};

// An address nothing can be opened at.
class Nowhere final : public RelayLink::Impl {
    void connect() override { over("unreachable"); }
    void write() override {}
    void sayGoodbye() override { m_io.stop(); }
};

std::unique_ptr<asio::ssl::context> tlsFor(const RelayLink::Options &o, const std::string &host)
{
    auto ctx = std::make_unique<asio::ssl::context>(asio::ssl::context::tls_client);
    SSL_CTX_set_min_proto_version(ctx->native_handle(), TLS1_2_VERSION);
    ctx->set_verify_mode(asio::ssl::verify_peer);
    if (o.caFile.empty()) return SystemTrust::apply(*ctx, host) ? std::move(ctx) : nullptr;
    error_code e;
    ctx->load_verify_file(o.caFile, e);
    ctx->set_verify_callback(asio::ssl::host_name_verification(host));
    return e ? nullptr : std::move(ctx);
}

} // namespace

RelayLink::RelayLink(Options o)
{
    const auto t = Target::of(o);
    if (t && !t->tls) d = std::make_unique<Socket<beast::tcp_stream>>(std::move(o), *t, nullptr);
    if (t && t->tls)
        if (auto ctx = tlsFor(o, t->host)) {
            auto &ref = *ctx;
            d = std::make_unique<Socket<asio::ssl::stream<beast::tcp_stream>>>(std::move(o), *t, std::move(ctx), ref);
        }
    if (!d) d = std::make_unique<Nowhere>();
}

RelayLink::~RelayLink() { d->close(); }

void RelayLink::open(Events events) { d->open(std::move(events)); }
void RelayLink::send(std::string message) { d->send(std::move(message)); }
std::size_t RelayLink::queued() const { return d->queued(); }
void RelayLink::close() { d->close(); }

} // namespace updraft::desk_net
