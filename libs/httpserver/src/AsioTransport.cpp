#include "AsioTransport.h"

#include "Socket.h"
#include "updraft/tls_openssl/OpenSsl.h"

#ifdef _MSC_VER
#pragma warning(disable : 4702) // unreachable code in the templates of Beast
#endif

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

#include <array>
#include <algorithm>
#include <deque>
#include <iostream>
#include <map>
#include <iterator>
#include <mutex>
#include <set>
#include <thread>

#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace updraft::http
{

namespace
{

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace websocket = beast::websocket;
using namespace std::chrono_literals;
using boost::system::error_code;
using tcp = asio::ip::tcp;
using Body = Responder::Connection::Body;

// The loop as seen from other threads. Once the server shuts down it is gone, and what they still say is dropped.
struct Gate
{
    std::mutex lock;
    asio::io_context* io = nullptr;

    template <class F>
    void post(F f)
    {
        const std::lock_guard g(lock);

        if (io)
        {
            asio::post(*io, std::move(f));
        }
    }
};

// What a connection has to say about itself, and what it is to send. It outlives the connection in whoever holds a handle.
struct Shared
{
    std::atomic<bool> open{ true };
    std::atomic<std::size_t> queued{ 0 };
    std::mutex lock;
    std::deque<WebSocket::Message> fresh; // sent, and not seen by the loop yet: asio keeps no order between threads
};

// One connection, whatever it runs on. Everything here is on the loop's thread.
class Peerless
{
public:
    virtual ~Peerless() = default;
    virtual void answer(std::string head, Body body) = 0;
    virtual void beginStream(std::string head) = 0;
    virtual void beginSocket(const Request& r, WebSocket::Options o, WebSocket::Events e) = 0;
    virtual void takeFresh() = 0;
    virtual void resume() = 0;
    virtual void finish(const std::string& why) = 0; // closes, after what is waiting to be sent
    virtual void drop() = 0;
};

// How the rest of the program holds a connection: it keeps nothing of the loop alive.
class Handle
{
public:
    Handle(std::shared_ptr<Gate> gate, std::weak_ptr<Peerless> c, std::shared_ptr<Shared> shared)
        : m_gate(std::move(gate)),
          m_c(std::move(c)),
          m_shared(std::move(shared))
    {}

    template <class F>
    void tell(F f) const
    {
        m_gate->post(
            [c = m_c, f = std::move(f)]() mutable
            {
                if (const auto alive = c.lock())
                {
                    f(*alive);
                }
            });
    }

    // As tell(), or `gone` when the connection ended first.
    template <class F, class G>
    void tellOr(F f, G gone) const
    {
        m_gate->post(
            [c = m_c, f = std::move(f), g = std::move(gone)]() mutable
            {
                if (const auto alive = c.lock())
                {
                    f(*alive);
                }
                else
                {
                    g();
                }
            });
    }

    void send(WebSocket::Message m) const
    {
        if (!m_shared->open)
        {
            return;
        }

        {
            const std::lock_guard l(m_shared->lock);
            m_shared->queued += m->size();
            m_shared->fresh.push_back(std::move(m));
        }

        tell(
            [](Peerless& c)
            {
                c.takeFresh();
            });
    }

    void close(const std::string& why) const
    {
        tell(
            [why](Peerless& c)
            {
                c.finish(why);
            });
    }

    bool open() const { return m_shared->open; }

    std::size_t queued() const { return m_shared->queued; }

private:
    std::shared_ptr<Gate> m_gate;
    std::weak_ptr<Peerless> m_c;
    std::shared_ptr<Shared> m_shared;
};

class OpenStream final : public Stream
{
public:
    explicit OpenStream(Handle h)
        : m_h(std::move(h))
    {}

    void send(std::string bytes) override
    {
        if (!bytes.empty())
        {
            m_h.send(std::make_shared<const std::string>(std::move(bytes)));
        }
    }

    void close() override { m_h.close({}); }

    bool open() const override { return m_h.open(); }

    std::size_t queued() const override { return m_h.queued(); }

private:
    Handle m_h;
};

class OpenSocket final : public WebSocket
{
public:
    explicit OpenSocket(Handle h)
        : m_h(std::move(h))
    {}

    void send(Message m) override { m_h.send(std::move(m)); }

    void resume() override
    {
        m_h.tell(
            [](Peerless& c)
            {
                c.resume();
            });
    }

    void close(const std::string& why) override { m_h.close(why); }

    bool open() const override { return m_h.open(); }

    std::size_t queued() const override { return m_h.queued(); }

private:
    Handle m_h;
};

class Answering final : public Responder::Connection
{
public:
    Answering(Handle h, std::shared_ptr<Shared> s)
        : m_h(std::move(h)),
          m_shared(std::move(s))
    {}

    void write(std::string bytes) override { writeStreamed(std::move(bytes), {}); }

    void writeStreamed(std::string head, Body body) override
    {
        m_shared->open = false;
        m_h.tell(
            [h = std::move(head), b = std::move(body)](Peerless& c) mutable
            {
                c.answer(std::move(h), std::move(b));
            });
    }

    void abort() override
    {
        m_h.tell(
            [](Peerless& c)
            {
                c.drop();
            });
    }

    bool open() const override { return m_h.open(); }

    std::shared_ptr<Stream> stream(std::string head) override
    {
        m_h.tell(
            [h = std::move(head)](Peerless& c) mutable
            {
                c.beginStream(std::move(h));
            });
        return std::make_shared<OpenStream>(m_h);
    }

    std::shared_ptr<WebSocket> upgrade(const Request& r, WebSocket::Options o, WebSocket::Events e) override
    {
        const auto closed = e.closed;
        m_h.tellOr(
            [r, o, e = std::move(e)](Peerless& c) mutable
            {
                c.beginSocket(r, o, std::move(e));
            },
            [closed]
            {
                if (closed)
                {
                    closed();
                }
            });
        return std::make_shared<OpenSocket>(m_h);
    }

private:
    Handle m_h;
    std::shared_ptr<Shared> m_shared;
};

using Everyone = std::set<std::shared_ptr<Peerless>>;

// One request and its answer, or a stream or a WebSocket in place of the answer.
template <class S>
class Connection final : public Peerless, public std::enable_shared_from_this<Connection<S>>
{
public:
    template <class... A>
    explicit Connection(Everyone& all, A&&... a)
        : m_all(all),
          m_stream(std::forward<A>(a)...),
          m_timer(m_stream.get_executor())
    {}

    // `seat`: held until the request is there.
    void start(const HttpServer::Options& o, const HttpServer::Handler& h, const std::shared_ptr<Gate>& gate, Peer peer,
               std::shared_ptr<void> seat)
    {
        m_seat = std::move(seat);
        m_stalled = o.stalled;
        const Handle handle(gate, this->weak_from_this(), m_shared);
        m_handler = [this, h](const ResponderPtr& r, const Request& q)
        {
            m_upgrade = Responder::isUpgrade(q);
            h(r, q);
        };

        m_intake = std::make_unique<Intake>(
            o, m_handler, std::make_shared<Responder>(std::make_shared<Answering>(handle, m_shared)), std::move(peer));
        limit(30s); // for the whole request

        if constexpr (kTls)
        {
            m_stream.async_handshake(asio::ssl::stream_base::server, then(
                                                                         [this](error_code e, auto...)
                                                                         {
                                                                             return e ? drop() : read();
                                                                         }));
        }
        else
        {
            read();
        }
    }

    void answer(std::string head, Body body) override
    {
        if (m_gone)
        {
            return;
        }

        m_answered = true;
        m_body = std::move(body);
        m_rest = m_body.length;
        m_piece = std::move(head);
        writePiece();
    }

    void beginStream(std::string head) override
    {
        if (m_gone)
        {
            return;
        }

        m_streaming = true;
        m_out.push_front(std::make_shared<const std::string>(std::move(head)));
        m_shared->queued += m_out.front()->size();
        takeFresh();
        writeNext();
    }

    void beginSocket(const Request& r, WebSocket::Options o, WebSocket::Events e) override
    {
        m_events = std::move(e);

        if (m_gone)
        {
            return over();
        }

        m_ws.emplace(std::move(m_stream));
        m_ws->set_option(websocket::stream_base::timeout{ 10s, o.idle, true });

        if (!o.headers.empty())
        {
            m_ws->set_option(websocket::stream_base::decorator(
                [more = o.headers](websocket::response_type& a)
                {
                    for (const auto& [k, v] : more)
                    {
                        a.set(k, v);
                    }
                }));
        }

        m_ws->read_message_max(o.maxMessage);
        m_ws->write_buffer_bytes(64 * 1024);
        m_ws->binary(o.binary);
        m_ws->auto_fragment(false);
        m_ask.method(beast::http::verb::get);
        m_ask.target("/");
        m_ask.version(11);

        for (const auto& [k, v] : r.headers)
        {
            m_ask.set(k, v);
        }

        m_ws->async_accept(m_ask, then(
                                      [this](error_code failed, auto...)
                                      {
                                          if (failed || m_gone)
                                          {
                                              return drop();
                                          }

                                          m_wsOpen = true;

                                          if (m_events.opened)
                                          {
                                              m_events.opened();
                                          }

                                          receive();
                                          takeFresh();
                                          writeNext();

                                          if (m_finishing && m_out.empty())
                                          {
                                              sayGoodbye();
                                          }
                                      }));
    }

    void takeFresh() override
    {
        {
            const std::lock_guard l(m_shared->lock);
            std::move(m_shared->fresh.begin(), m_shared->fresh.end(), std::back_inserter(m_out));
            m_shared->fresh.clear();
        }

        writeNext();
    }

    void resume() override
    {
        if (m_held.empty() || m_gone)
        {
            return;
        }

        offer();

        if (m_left && m_held.empty())
        {
            return drop();
        }

        receive();
    }

    void finish(const std::string& why) override
    {
        if (m_gone || m_finishing)
        {
            return;
        }

        m_finishing = true;
        m_why = why;
        limit(5s); // for a client that takes nothing any more
        takeFresh();

        if (!m_out.empty() || m_writing)
        {
            return;
        }

        if (m_wsOpen)
        {
            sayGoodbye();
        }
        else if (m_streaming)
        {
            goodEnd();
        }
    }

    void drop() override
    {
        if (std::exchange(m_gone, true))
        {
            return;
        }

        const auto keep = this->shared_from_this();
        m_shared->open = false;
        m_timer.cancel();
        error_code ignored;
        tcp::socket& s = m_ws ? beast::get_lowest_layer(*m_ws).socket() : beast::get_lowest_layer(m_stream).socket();
        s.close(ignored);
        m_seat.reset();
        m_intake.reset(); // its responder points back here
        m_all.erase(keep);
        over();
    }

private:
    static constexpr bool kTls = !std::is_same_v<S, beast::tcp_stream>;
    static constexpr std::uint64_t kPiece = 256 * 1024;
    static constexpr std::size_t kAhead = 256 * 1024,
                                 kPerMessage = 64; // held back; an empty message costs something too

    // A completion handler that keeps this connection alive.
    template <class F>
    auto then(F f)
    {
        return [self = this->shared_from_this(), f = std::move(f)](auto&&... a) mutable
        {
            f(std::forward<decltype(a)>(a)...);
        };
    }

    void limit(std::chrono::seconds time)
    {
        m_timer.expires_after(time);
        m_timer.async_wait(
            [weak = this->weak_from_this()](error_code e)
            {
                if (const auto self = weak.lock(); self && !e)
                {
                    self->drop();
                }
            });
    }

    // The request; after it only whether the client is still there. Not once it asks for a WebSocket, which reads for itself.
    void read()
    {
        if (m_reading || m_gone)
        {
            return;
        }

        m_reading = true;
        m_stream.async_read_some(
            asio::buffer(m_in),
            then(
                [this](error_code e, std::size_t n)
                {
                    m_reading = false;

                    if (m_gone)
                    {
                        return; // it was read just before drop(), which closes the socket but cannot take this back
                    }

                    if (m_ending && !m_hungUp)
                    {
                        return goodEnd();
                    }

                    if (e)
                    {
                        return drop();
                    }

                    if (m_hungUp)
                    {
                        return drain();
                    }

                    if (!m_intake->done())
                    {
                        m_intake->feed(m_in.data(), n);
                    }

                    if (m_intake->done())
                    {
                        m_seat.reset();
                    }

                    if (m_intake->done() && !m_answered && !m_finishing)
                    {
                        m_timer.cancel();
                    }

                    if (!m_upgrade)
                    {
                        read();
                    }
                }));
    }

    // ---------- an answer

    void writePiece()
    {
        limit(m_stalled);
        // each part that goes out buys more time: a slow client is served, one that takes nothing is not
        const auto onward = [this](error_code e, std::size_t n)
        {
            if (!e && n > 0)
            {
                limit(m_stalled);
            }

            return asio::transfer_all()(e, n);
        };

        asio::async_write(m_stream, asio::buffer(m_piece), onward,
                          then(
                              [this](error_code e, std::size_t)
                              {
                                  if (e || m_gone)
                                  {
                                      return drop();
                                  }

                                  if (m_rest == 0)
                                  {
                                      return goodEnd();
                                  }

                                  m_piece.resize(std::size_t(std::min(m_rest, kPiece)));
                                  const long n = m_body.read(m_piece.data(), m_piece.size());

                                  if (n <= 0)
                                  {
                                      return drop();
                                  }

                                  m_piece.resize(std::size_t(n));
                                  m_rest -= std::uint64_t(n);
                                  writePiece();
                              }));
    }

    // Everything is sent. The client closes, or gets two seconds: closing first could take the answer away from it.
    void goodEnd()
    {
        if (m_gone)
        {
            return;
        }

        if (!std::exchange(m_ending, true))
        {
            limit(2s);
        }

        if constexpr (kTls)
        {
            if (m_reading)
            {
                return beast::get_lowest_layer(m_stream).cancel(); // read() comes back here
            }

            m_stream.async_shutdown(then(
                [this](auto...)
                {
                    hangUp();
                }));
        }
        else
        {
            hangUp();
        }
    }

    void hangUp()
    {
        if (m_gone || std::exchange(m_hungUp, true))
        {
            return;
        }

        error_code ignored;
        beast::get_lowest_layer(m_stream).socket().shutdown(tcp::socket::shutdown_send, ignored);

        if (!m_reading)
        {
            drain();
        }
    }

    void drain()
    {
        beast::get_lowest_layer(m_stream).async_read_some(asio::buffer(m_in), then(
                                                                                  [this](error_code e, std::size_t)
                                                                                  {
                                                                                      return e ? drop() : drain();
                                                                                  }));
    }

    // ---------- a stream or a WebSocket

    void writeNext()
    {
        if (m_writing || m_gone || m_out.empty() || !(m_streaming || m_wsOpen))
        {
            return;
        }

        m_writing = true;

        auto done = then(
            [this](error_code e, std::size_t)
            {
                wrote(e);
            });
        if (m_ws)
        {
            m_ws->async_write(asio::buffer(*m_out.front()), std::move(done));
        }
        else
        {
            asio::async_write(m_stream, asio::buffer(*m_out.front()), std::move(done));
        }
    }

    void wrote(error_code e)
    {
        m_writing = false;

        if (e || m_gone)
        {
            return drop();
        }

        m_shared->queued -= m_out.front()->size();
        m_out.pop_front();

        if (m_events.sent)
        {
            m_events.sent(m_shared->queued);
        }

        writeNext();

        if (!m_finishing || !m_out.empty() || m_writing)
        {
            return;
        }

        if (m_ws)
        {
            sayGoodbye();
        }
        else
        {
            goodEnd();
        }
    }

    // It reads a little ahead of what is wanted: only a read tells that the client is gone or answers pings.
    void receive()
    {
        if (m_gone || m_finishing || m_left || m_receiving || m_heldBytes >= kAhead)
        {
            return;
        }

        m_receiving = true;
        m_ws->async_read(m_buffer, then(
                                       [this](error_code e, std::size_t)
                                       {
                                           m_receiving = false;

                                           if (m_gone)
                                           {
                                               return;
                                           }

                                           if (e)
                                           {
                                               return clientLeft();
                                           }

                                           m_held.push_back(std::make_shared<const std::string>(
                                               beast::buffers_to_string(m_buffer.data())));
                                           m_heldBytes += m_held.back()->size() + kPerMessage;
                                           m_buffer.consume(m_buffer.size());
                                           offer();
                                           receive();
                                       }));
    }

    // In order, until one is not wanted: resume() offers it again.
    void offer()
    {
        while (!m_held.empty())
        {
            const WebSocket::Message m = m_held.front();

            if (m_events.message && !m_events.message(m))
            {
                return;
            }

            m_heldBytes -= m->size() + kPerMessage;
            m_held.pop_front();
        }
    }

    // What it said last may still be wanted, but not for ever.
    void clientLeft()
    {
        if (m_held.empty() || m_finishing)
        {
            return drop();
        }

        m_left = true;
        limit(5s);
    }

    void sayGoodbye()
    {
        if (!std::exchange(m_wsOpen, false))
        {
            return;
        }

        m_ws->async_close({ websocket::close_code::normal, m_why }, then(
                                                                        [this](error_code)
                                                                        {
                                                                            drop();
                                                                        }));
    }

    void over()
    {
        const auto e = std::exchange(m_events, {}); // what it holds may hold this
        if (e.closed)
        {
            e.closed();
        }
    }

    Everyone& m_all;
    S m_stream;
    std::shared_ptr<void> m_seat;
    std::chrono::seconds m_stalled{ 60 };
    asio::steady_timer m_timer;
    std::shared_ptr<Shared> m_shared = std::make_shared<Shared>();
    HttpServer::Handler m_handler;
    std::unique_ptr<Intake> m_intake;
    std::array<char, 16 * 1024> m_in;
    std::string m_piece;
    Body m_body; // a long answer's rest, read as the client takes it
    std::uint64_t m_rest = 0;
    std::optional<websocket::stream<S>> m_ws;
    websocket::request_type m_ask;
    WebSocket::Events m_events;
    beast::flat_buffer m_buffer;
    std::deque<WebSocket::Message> m_held; // read, and not wanted yet
    std::size_t m_heldBytes = 0;
    std::deque<WebSocket::Message> m_out;
    std::string m_why;
    bool m_reading = false, m_upgrade = false, m_answered = false, m_streaming = false, m_wsOpen = false;
    bool m_writing = false, m_receiving = false, m_left = false, m_finishing = false, m_ending = false,
         m_hungUp = false, m_gone = false;
};

class AsioServer final : public Transport
{
public:
    AsioServer(const HttpServer::Options& o, const HttpServer::Handler& h)
        : m_opt(o),
          m_listener(m_io)
    {
        m_handler = [this, h](const ResponderPtr& r, const Request& q)
        {
            asio::post(m_work,
                       [h, r, q]
                       {
                           answer(h, r, q);
                       });
        };
    }

    ~AsioServer() override
    {
        {
            const std::lock_guard g(m_gate->lock);
            m_gate->io = nullptr;
        }

        m_work.stop(); // a handler that is running ends; those waiting are not called
        m_work.join();

        if (!m_thread.joinable())
        {
            return;
        }

        asio::post(m_io,
                   [this]
                   {
                       while (!m_all.empty())
                       {
                           const auto c = *m_all.begin();
                           c->drop();
                           m_all.erase(c);
                       }

                       m_io.stop();
                   });
        m_thread.join();
    }

    bool start(std::string* err) override
    {
        if (!m_opt.tlsCert.empty())
        {
            SSL_CTX* c = tls::OpenSsl::serverContext(m_opt.tlsCert, m_opt.tlsKey, err);

            if (!c)
            {
                return false;
            }

            m_tls = std::make_unique<asio::ssl::context>(c); // its own from here on
        }

        const int fd = Socket::listenOn(m_opt.bindAddress, m_opt.port, err);

        if (fd < 0)
        {
            return false;
        }

        m_port = Socket::localPort(fd);
        error_code e;
        m_listener.assign(Socket::isV6(fd) ? tcp::v6() : tcp::v4(), tcp::acceptor::native_handle_type(fd), e);

        if (e)
        {
            *err = "cannot listen: " + e.message();
            Socket::close(fd);
            return false;
        }

        m_gate->io = &m_io;
        accept();
        m_thread = std::thread(
            [this]
            {
                m_io.run();
            });
        return true;
    }

    std::uint16_t port() const override { return m_port; }

private:
    // What goes wrong with one request ends that request, and not the server.
    static void answer(const HttpServer::Handler& h, const ResponderPtr& r, const Request& q)
    {
        try
        {
            h(r, q);
        }
        catch (const std::exception& e)
        {
            std::cerr << "error: " << q.method << " failed: " << e.what() << "\n";
            r->sendJson(500, base::Json().set("ok", false).set("message", "the server could not answer that"));
        }
    }

    // Some file handles stay free for the database, for files and for connections of our own.
    static std::size_t room()
    {
        constexpr std::size_t kMost = 20000, kReserve = 96;

#ifndef _WIN32
        rlimit files{};
        if (getrlimit(RLIMIT_NOFILE, &files) == 0 && files.rlim_cur != RLIM_INFINITY)
        {
            return std::min<std::size_t>(kMost, files.rlim_cur > 2 * kReserve ? std::size_t(files.rlim_cur) - kReserve
                                                                              : std::size_t(files.rlim_cur) / 2);
        }
#endif

        return kMost;
    }

    // A place among those of its network that have not asked for anything yet; null when there is none.
    std::shared_ptr<void> seatFor(const Peer& peer)
    {
        const std::string who = peer.network;

        if (m_all.size() >= m_room || (!m_opt.proxies.contains(peer) && (*m_unasked)[who] >= m_opt.maxUnasked))
        {
            return nullptr;
        }

        ++(*m_unasked)[who];
        return std::shared_ptr<void>(nullptr,
                                     [counts = m_unasked, who](void*)
                                     {
                                         if (--(*counts)[who] == 0)
                                         {
                                             counts->erase(who);
                                         }
                                     });
    }

    void accept()
    {
        m_listener.async_accept(
            [this](error_code e, tcp::socket s)
            {
                if (e == asio::error::operation_aborted)
                {
                    return;
                }

                if (!e)
                {
                    begin(std::move(s));
                }
                else if (e == asio::error::no_descriptors)
                {
                    return acceptLater();
                }

                accept();
            });
    }

    // Out of file handles: trying again at once would only spin.
    void acceptLater()
    {
        m_pause.expires_after(100ms);
        m_pause.async_wait(
            [this](error_code e)
            {
                if (!e)
                {
                    accept();
                }
            });
    }

    void begin(tcp::socket s)
    {
        error_code ignored;
        s.set_option(tcp::no_delay(true), ignored);
        Peer peer = Socket::peerOf(int(s.native_handle()));
        std::shared_ptr<void> seat = seatFor(peer);

        if (!seat.use_count())
        {
            return; // hung up on
        }

        beast::tcp_stream stream(std::move(s));
        if (m_tls)
        {
            add(std::make_shared<Connection<asio::ssl::stream<beast::tcp_stream>>>(m_all, std::move(stream), *m_tls),
                std::move(peer), std::move(seat));
        }
        else
        {
            add(std::make_shared<Connection<beast::tcp_stream>>(m_all, std::move(stream)), std::move(peer),
                std::move(seat));
        }
    }

    template <class C>
    void add(const std::shared_ptr<C>& c, Peer peer, std::shared_ptr<void> seat)
    {
        m_all.insert(c);
        c->start(m_opt, m_handler, m_gate, std::move(peer), std::move(seat));
    }

    const HttpServer::Options& m_opt;
    HttpServer::Handler m_handler; // calls the real one on m_work
    std::shared_ptr<Gate> m_gate = std::make_shared<Gate>();
    std::unique_ptr<asio::ssl::context> m_tls;
    const std::size_t m_room = m_opt.maxConnections ? m_opt.maxConnections : room();
    std::shared_ptr<std::map<std::string, std::size_t>> m_unasked =
        std::make_shared<std::map<std::string, std::size_t>>(); // on the loop's thread
    asio::io_context m_io{ 1 };
    tcp::acceptor m_listener;
    asio::steady_timer m_pause{ m_io };
    Everyone m_all;
    asio::thread_pool m_work{ 1 };
    std::atomic<std::uint16_t> m_port{ 0 };
    std::thread m_thread;
};

} // namespace

std::unique_ptr<Transport> AsioTransport::make(const HttpServer::Options& o, const HttpServer::Handler& h)
{
    return std::make_unique<AsioServer>(o, h);
}

} // namespace updraft::http
