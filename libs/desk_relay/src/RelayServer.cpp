#include "updraft/desk_relay/RelayServer.h"

#include "updraft/fleet/DesktopGrant.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace updraft::desk_relay {

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
using tcp = asio::ip::tcp;
using boost::system::error_code;

std::optional<RelayPath> RelayPath::parse(std::string_view target)
{
    static constexpr std::string_view kMark = "/v1/desk/";
    const std::size_t at = target.rfind(kMark);
    if (at == std::string_view::npos) return std::nullopt;
    const std::string_view rest = target.substr(at + kMark.size());
    const std::string_view session = rest.substr(0, 32), role = rest.substr(session.size());
    if (!fleet::DesktopGrant::validSession(session) || (role != "/agent" && role != "/viewer")) return std::nullopt;
    return RelayPath{std::string(session), role == "/agent"};
}

namespace {

using Message = std::shared_ptr<const std::string>;

// One side's socket, whatever it runs on. Everything here is on the relay's one thread.
class Side {
public:
    virtual ~Side() = default;
    virtual void deliver(Message m) = 0;
    virtual void readOn() = 0;                       // go on reading after deliver() elsewhere was full
    virtual void close(const std::string &why) = 0;
    virtual std::size_t queued() const = 0;
};
using SidePtr = std::shared_ptr<Side>;

struct Session {
    base::TimePoint until{};
    SidePtr sides[2];                                // viewer, agent
    bool paired = false;
};

} // namespace

struct RelayServer::Impl {
    explicit Impl(const Options &o) : opt(o), acceptor(io), sweep(io) {}

    const Options &opt;
    std::size_t connections = 0;                     // before the loop: its last handlers count themselves out
    asio::io_context io{1};
    std::unique_ptr<asio::ssl::context> tls;
    tcp::acceptor acceptor;
    asio::steady_timer sweep;
    std::thread thread;
    std::uint16_t port = 0;
    mutable std::mutex lock;                         // the sessions: allow() comes from the fleet server's thread
    std::map<std::string, Session> sessions;

    bool listen(std::string *err);
    bool loadTls(std::string *err);
    void accept();
    void tick();

    // 0 = join it, else the HTTP status to refuse with.
    unsigned refusal(const std::string &target, const std::string &authorization, RelayPath *path) const;
    bool join(const RelayPath &p, const SidePtr &side);
    void leave(const RelayPath &p, const Side *side);
    SidePtr other(const RelayPath &p) const;
};

namespace {

class Tokens {
public:
    // Compares every character whatever differs, so the time taken says nothing about the ticket.
    static bool same(std::string_view a, std::string_view b)
    {
        if (a.size() != b.size()) return false;
        unsigned diff = 0;
        for (std::size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
        return diff == 0;
    }
};

// One connection: TLS when there is any, the upgrade request, then messages in both directions.
template <class Stream> class Connection final : public Side, public std::enable_shared_from_this<Connection<Stream>> {
public:
    template <class... A> Connection(RelayServer::Impl &server, A &&...a) : m_server(server), m_ws(std::forward<A>(a)...) { ++m_server.connections; }
    ~Connection() override { --m_server.connections; }

    void start()
    {
        beast::get_lowest_layer(m_ws).expires_after(std::chrono::seconds(10));
        if constexpr (kTls)
            m_ws.next_layer().async_handshake(asio::ssl::stream_base::server, then([this](error_code e) { if (!e) readRequest(); }));
        else
            readRequest();
    }

    void deliver(Message m) override
    {
        m_queued += m->size();
        m_out.push_back(std::move(m));
        write();
    }
    std::size_t queued() const override { return m_queued; }
    void readOn() override
    {
        if (!m_paused) return;
        m_paused = false;
        forward();
    }
    void close(const std::string &why) override
    {
        if (m_closing) return;
        m_closing = true;
        m_why = why;
        if (m_out.empty()) sayGoodbye();
    }

private:
    static constexpr bool kTls = !std::is_same_v<Stream, beast::tcp_stream>;

    // A completion handler that keeps this connection alive.
    template <class F> auto then(F f)
    {
        return [self = this->shared_from_this(), f = std::move(f)](error_code e, auto &&...) mutable { f(e); };
    }

    void readRequest()
    {
        m_parser.emplace();
        m_parser->header_limit(8 * 1024);
        m_parser->body_limit(1024);
        http::async_read(m_ws.next_layer(), m_buffer, *m_parser, then([this](error_code e) { if (!e) upgrade(); }));
    }

    void upgrade()
    {
        const auto &r = m_parser->get();
        const std::string authorization(r[http::field::authorization]);
        unsigned status = websocket::is_upgrade(r) ? m_server.refusal(std::string(r.target()), authorization, &m_path) : 400;
        if (status == 0 && !m_server.join(m_path, this->shared_from_this())) status = 409;
        if (status != 0) return refuse(status);
        m_joined = true;
        beast::get_lowest_layer(m_ws).expires_never();   // the WebSocket has its own timeouts
        m_ws.set_option(websocket::stream_base::timeout{std::chrono::seconds(10), std::chrono::seconds(20), true});
        m_ws.read_message_max(m_server.opt.maxMessage);
        m_ws.write_buffer_bytes(64 * 1024);
        m_ws.binary(true);
        m_ws.auto_fragment(false);
        m_ws.async_accept(r, then([this](error_code e) {
            if (e) return gone();
            m_open = true;
            read();
            if (const SidePtr o = m_server.other(m_path)) o->readOn();   // it may have been waiting for this side
            write();
        }));
    }

    void refuse(unsigned status)
    {
        auto answer = std::make_shared<http::response<http::empty_body>>(http::status(status), 11);
        answer->set(http::field::connection, "close");
        answer->prepare_payload();
        http::async_write(m_ws.next_layer(), *answer, then([this, answer](error_code) { beast::get_lowest_layer(m_ws).close(); }));
    }

    void read()
    {
        if (m_closing) return;
        m_buffer.consume(m_buffer.size());
        m_ws.async_read(m_buffer, then([this](error_code e) {
            if (e) return gone();
            forward();
        }));
    }

    // The message in the buffer goes to the other side; while that is missing or full, nothing more is read here.
    void forward()
    {
        const SidePtr o = m_server.other(m_path);
        if (!o || o->queued() > m_server.opt.maxQueued) { m_paused = true; return; }
        o->deliver(std::make_shared<const std::string>(beast::buffers_to_string(m_buffer.data())));
        read();
    }

    // One at a time: letting the other side read on can bring the next message while this one is being finished.
    void write()
    {
        if (!m_open || m_writing || m_out.empty()) return;
        m_writing = true;
        m_ws.async_write(asio::buffer(*m_out.front()), then([this](error_code e) {
            m_writing = false;
            if (e) return gone();
            m_queued -= m_out.front()->size();
            m_out.pop_front();
            if (m_queued < m_server.opt.maxQueued / 2)
                if (const SidePtr o = m_server.other(m_path)) o->readOn();
            write();
            if (m_closing && m_out.empty()) sayGoodbye();
        }));
    }

    void sayGoodbye()
    {
        if (!m_open) return beast::get_lowest_layer(m_ws).close();
        m_open = false;
        m_ws.async_close({websocket::close_code::normal, m_why}, then([](error_code) {}));
    }

    void gone()
    {
        m_closing = true;
        m_open = false;
        m_paused = false;
        if (std::exchange(m_joined, false)) m_server.leave(m_path, this);
    }

    RelayServer::Impl &m_server;
    websocket::stream<Stream> m_ws;
    beast::flat_buffer m_buffer;
    std::optional<http::request_parser<http::string_body>> m_parser;
    RelayPath m_path;
    std::deque<Message> m_out;
    std::size_t m_queued = 0;
    bool m_joined = false, m_open = false, m_paused = false, m_closing = false, m_writing = false;
    std::string m_why;
};

} // namespace

bool RelayServer::Impl::loadTls(std::string *err)
{
    if (opt.tlsCert.empty()) return true;
    tls = std::make_unique<asio::ssl::context>(asio::ssl::context::tls_server);
    SSL_CTX_set_min_proto_version(tls->native_handle(), TLS1_2_VERSION);
    SSL_CTX_set_options(tls->native_handle(), SSL_OP_NO_COMPRESSION | SSL_OP_NO_RENEGOTIATION);
    error_code e;
    tls->use_certificate_chain_file(opt.tlsCert, e);
    if (!e) tls->use_private_key_file(opt.tlsKey, asio::ssl::context::pem, e);
    if (e) *err = "the desktop relay cannot use the TLS certificate or key: " + e.message();
    return !e;
}

bool RelayServer::Impl::listen(std::string *err)
{
    error_code e;
    const auto address = asio::ip::make_address(opt.bindAddress, e);
    if (e) { *err = "invalid address for the desktop relay: " + opt.bindAddress; return false; }
    if (!address.is_loopback() && opt.tlsCert.empty()) { *err = "without TLS the desktop relay only listens on this machine (127.0.0.1)"; return false; }
    const tcp::endpoint at(address, opt.port);
    acceptor.open(at.protocol(), e);
#ifndef _WIN32
    if (!e) acceptor.set_option(asio::socket_base::reuse_address(true), e);
#endif
    if (!e) acceptor.bind(at, e);
    if (!e) acceptor.listen(asio::socket_base::max_listen_connections, e);
    if (e) { *err = "the desktop relay cannot listen on port " + std::to_string(opt.port) + ": " + e.message(); return false; }
    port = acceptor.local_endpoint(e).port();
    return !e;
}

void RelayServer::Impl::accept()
{
    acceptor.async_accept([this](error_code e, tcp::socket s) {
        if (e == asio::error::operation_aborted) return;
        if (!e && connections < opt.maxConnections) {
            error_code ignored;
            s.set_option(tcp::no_delay(true), ignored);
            if (tls) std::make_shared<Connection<asio::ssl::stream<beast::tcp_stream>>>(*this, beast::tcp_stream(std::move(s)), *tls)->start();
            else std::make_shared<Connection<beast::tcp_stream>>(*this, std::move(s))->start();
        }
        accept();
    });
}

// Once a second: grants that ended take their sockets with them.
void RelayServer::Impl::tick()
{
    std::vector<SidePtr> over;
    {
        const std::lock_guard l(lock);
        const auto now = base::Time::now();
        for (auto it = sessions.begin(); it != sessions.end();) {
            if (it->second.until > now) { ++it; continue; }
            for (SidePtr &s : it->second.sides) if (s) over.push_back(std::move(s));
            it = sessions.erase(it);
        }
    }
    for (const SidePtr &s : over) s->close("expired");
    sweep.expires_after(std::chrono::seconds(1));
    sweep.async_wait([this](error_code e) { if (!e) tick(); });
}

unsigned RelayServer::Impl::refusal(const std::string &target, const std::string &authorization, RelayPath *path) const
{
    const auto p = RelayPath::parse(target);
    if (!p) return 404;
    const std::string ticket = p->agent ? fleet::RelayTicket::agent(opt.reportToken, p->session) : fleet::RelayTicket::viewer(opt.viewerKey, p->session);
    if (!Tokens::same(authorization, "Bearer " + ticket)) return 401;
    const std::lock_guard l(lock);
    const auto it = sessions.find(p->session);
    if (it == sessions.end()) return 404;
    if (it->second.sides[p->agent]) return 409;   // one viewer and one machine, never a second
    *path = *p;
    return 0;
}

bool RelayServer::Impl::join(const RelayPath &p, const SidePtr &side)
{
    const std::lock_guard l(lock);
    const auto it = sessions.find(p.session);
    if (it == sessions.end() || it->second.sides[p.agent]) return false;
    it->second.sides[p.agent] = side;
    it->second.paired = it->second.paired || it->second.sides[!p.agent];
    return true;
}

// Once both sides have met, the session ends with the first to leave; before that a side may come back.
void RelayServer::Impl::leave(const RelayPath &p, const Side *side)
{
    SidePtr left;
    {
        const std::lock_guard l(lock);
        const auto it = sessions.find(p.session);
        if (it == sessions.end() || it->second.sides[p.agent].get() != side) return;
        it->second.sides[p.agent].reset();
        if (!it->second.paired) return;
        left = std::move(it->second.sides[!p.agent]);
        sessions.erase(it);
    }
    if (left) left->close("peer-gone");
}

SidePtr RelayServer::Impl::other(const RelayPath &p) const
{
    const std::lock_guard l(lock);
    const auto it = sessions.find(p.session);
    return it == sessions.end() ? nullptr : it->second.sides[!p.agent];
}

RelayServer::RelayServer(Options o) : m_opt(std::move(o)), d(std::make_unique<Impl>(m_opt)) {}

RelayServer::~RelayServer()
{
    d->io.stop();
    if (d->thread.joinable()) d->thread.join();
    std::map<std::string, Session> last;   // the sockets go before what they run on
    {
        const std::lock_guard l(d->lock);
        last.swap(d->sessions);
    }
}

bool RelayServer::start(std::string *err)
{
    if (m_opt.reportToken.empty() || m_opt.viewerKey.empty()) { *err = "the desktop relay needs a report token"; return false; }
    if (!d->loadTls(err) || !d->listen(err)) return false;
    d->accept();
    d->tick();
    d->thread = std::thread([this] { d->io.run(); });
    return true;
}

std::uint16_t RelayServer::port() const { return d->port; }

bool RelayServer::hasRoomFor(const std::string &session) const
{
    const std::lock_guard l(d->lock);
    return fleet::DesktopGrant::validSession(session) && !d->sessions.contains(session) && d->sessions.size() < m_opt.maxSessions;
}

bool RelayServer::allow(const std::string &session, base::TimePoint until)
{
    if (!hasRoomFor(session)) return false;
    const std::lock_guard l(d->lock);
    d->sessions[session].until = until;
    return true;
}

bool RelayServer::has(const std::string &session) const
{
    const std::lock_guard l(d->lock);
    return d->sessions.contains(session);
}

void RelayServer::end(const std::string &session)
{
    const std::lock_guard l(d->lock);
    if (const auto it = d->sessions.find(session); it != d->sessions.end()) it->second.until = {};   // tick() closes what has ended
}

std::size_t RelayServer::sessions() const
{
    const std::lock_guard l(d->lock);
    return d->sessions.size();
}

} // namespace updraft::desk_relay
