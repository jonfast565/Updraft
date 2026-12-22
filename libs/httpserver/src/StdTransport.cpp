#include "Socket.h"
#include "StdTransport.h"
#include "updraft/io/EventLoop.h"
#include "updraft/tls_openssl/OpenSsl.h"

#include <map>
#include <mutex>
#include <thread>

namespace updraft::http {

namespace {

using namespace std::chrono_literals;
using io::EventLoop;

// The loop as seen from other threads: answers from a handler on another thread are posted through it, and once the
// server shuts down it is gone and they are dropped.
struct Gate {
    std::mutex lock;
    EventLoop *loop = nullptr;

    void post(EventLoop::Callback cb)
    {
        std::lock_guard g(lock);
        if (loop) loop->post(std::move(cb));
    }
};

// One accepted socket. Everything but write(), abort() and open() runs on the loop thread.
class StdConnection final : public Responder::Connection, public std::enable_shared_from_this<StdConnection> {
public:
    StdConnection(EventLoop &loop, std::shared_ptr<Gate> gate, int fd, std::unique_ptr<tls::Session> tls)
        : m_loop(loop), m_gate(std::move(gate)), m_fd(fd), m_tls(std::move(tls)) {}

    void write(std::string bytes) override { writeStreamed(std::move(bytes), {}); }
    void writeStreamed(std::string head, Body body) override
    {
        m_gate->post([self = shared_from_this(), h = std::move(head), b = std::move(body)]() mutable { self->answer(std::move(h), std::move(b)); });
    }
    void abort() override { m_gate->post([self = shared_from_this()] { self->close(); }); }
    bool open() const override { return m_open; }

    void begin(std::unique_ptr<Intake> intake, std::map<int, std::shared_ptr<StdConnection>> *all)
    {
        m_intake = std::move(intake);
        m_all = all;
        m_watch = m_loop.watch(m_fd, EventLoop::Read, [this](int ready) { onReady(ready); });
        m_timer = m_loop.after(30s, [this] { if (!m_intake->done()) close(); });   // a request must arrive in time
    }

    void close()
    {
        if (m_fd < 0) return;
        m_open = false;
        m_loop.unwatch(m_watch);
        m_loop.cancel(m_timer);
        Socket::close(m_fd);
        m_fd = -1;
        auto keep = shared_from_this();   // the intake's responder points back here: break that cycle
        m_intake.reset();
        m_all->erase(m_key);
    }
    void setKey(int key) { m_key = key; }

private:
    void onReady(int ready)
    {
        const auto keep = shared_from_this();   // closing may drop the last owner
        if (ready & EventLoop::Read) readSome();
        if (m_fd >= 0 && (ready & EventLoop::Write)) flush();
    }

    // Reads what is there; after the answer only drains, so closing does not reset the connection under the answer.
    void readSome()
    {
        char buf[16 * 1024];
        for (;;) {
            const long n = Socket::receive(m_fd, buf, sizeof buf);
            if (n == -1) return;
            if (n <= 0) return close();   // the client went away (or finished, once we have answered)
            if (!m_draining && !take(buf, std::size_t(n))) return;
            if (m_fd < 0) return;
        }
    }

    // Bytes from the socket: plaintext to the intake, ciphertext through the TLS session first. False once closed.
    bool take(const char *data, std::size_t size)
    {
        if (!m_tls) {
            m_intake->feed(data, size);
            return m_fd >= 0;
        }
        std::string plain, why;
        const bool ok = m_tls->receive({data, size}, &plain, &why);
        queue(m_tls->takeOutgoing());   // handshake records, or the alert of a failed one
        flush();
        if (m_fd < 0) return false;     // the send failed and closed the connection
        if (!ok || m_tls->peerClosed()) {
            close();
            return false;
        }
        if (!plain.empty()) m_intake->feed(plain.data(), plain.size());
        return m_fd >= 0;
    }

    void answer(std::string head, Body body)
    {
        if (m_fd < 0) return;
        m_open = false;
        m_answered = true;
        m_body = std::move(body);
        m_left = m_body.length;
        if (!queuePlain(std::move(head))) return close();
        flush();
    }

    // Plain answer bytes, through the TLS session when there is one; it is closed with the last of them.
    bool queuePlain(std::string bytes)
    {
        if (!m_tls) {
            queue(std::move(bytes));
            return true;
        }
        std::string why;
        if (!m_tls->send(bytes, &why)) return false;
        if (m_left == 0) m_tls->close();
        queue(m_tls->takeOutgoing());
        return true;
    }

    // The next piece of a streamed body, once everything before it has gone out.
    bool refill()
    {
        std::string chunk(std::size_t(std::min<std::uint64_t>(m_left, kChunk)), '\0');
        const long n = m_body.read(chunk.data(), chunk.size());
        if (n <= 0) return false;
        chunk.resize(std::size_t(n));
        m_left -= std::uint64_t(n);
        return queuePlain(std::move(chunk));
    }

    void queue(std::string bytes)
    {
        if (m_sent == m_out.size()) {
            m_out.clear();
            m_sent = 0;
        }
        m_out += bytes;
    }

    void flush()
    {
        while (m_fd >= 0 && (m_sent < m_out.size() || m_left > 0)) {
            if (m_sent == m_out.size()) {
                if (!refill()) return close();
                continue;
            }
            const long n = Socket::send(m_fd, m_out.data() + m_sent, m_out.size() - m_sent);
            if (n == -1) return m_loop.modify(m_watch, EventLoop::Read | EventLoop::Write);
            if (n < 0) return close();
            m_sent += std::size_t(n);
        }
        if (m_fd < 0) return;
        m_loop.modify(m_watch, EventLoop::Read);
        if (!m_answered || m_draining) return;
        Socket::shutdownWrite(m_fd);   // then wait for the client to close, at most two seconds
        m_draining = true;
        m_loop.cancel(m_timer);
        m_timer = m_loop.after(2s, [this] { close(); });
    }

    EventLoop &m_loop;
    std::shared_ptr<Gate> m_gate;
    int m_fd;
    std::unique_ptr<tls::Session> m_tls;   // null for plain HTTP
    int m_key = -1;
    std::atomic<bool> m_open{true};
    std::unique_ptr<Intake> m_intake;
    std::map<int, std::shared_ptr<StdConnection>> *m_all = nullptr;
    EventLoop::Id m_watch = 0, m_timer = 0;
    static constexpr std::uint64_t kChunk = 256 * 1024;
    std::string m_out;
    std::size_t m_sent = 0;
    Body m_body;             // a streamed answer's body, read as the socket drains
    std::uint64_t m_left = 0;
    bool m_answered = false;
    bool m_draining = false;
};

class StdServer final : public Transport {
public:
    StdServer(const HttpServer::Options &o, const HttpServer::Handler &h) : m_opt(o), m_handler(h) {}

    ~StdServer() override
    {
        if (!m_thread.joinable()) return;
        {
            std::lock_guard g(m_gate->lock);
            m_gate->loop = nullptr;
        }
        m_loop.post([this] { shutdown(); });
        m_loop.stop();
        m_thread.join();
    }

    bool start(std::string *err) override
    {
        if (!m_opt.tlsCert.empty() && !(m_tls = tls::OpenSsl::server(m_opt.tlsCert, m_opt.tlsKey, err))) return false;
        m_listener = Socket::listenOn(m_opt.bindAddress, m_opt.port, err);
        if (m_listener < 0) return false;
        m_port = Socket::localPort(m_listener);
        m_gate->loop = &m_loop;
        m_loop.watch(m_listener, EventLoop::Read, [this](int) { acceptAll(); });
        m_thread = std::thread([this] { m_loop.run(); });
        return true;
    }
    std::uint16_t port() const override { return m_port; }

private:
    void acceptAll()
    {
        Peer peer;
        for (int fd = Socket::accept(m_listener, &peer); fd >= 0; fd = Socket::accept(m_listener, &peer)) {
            auto c = std::make_shared<StdConnection>(m_loop, m_gate, fd, m_tls ? m_tls->accept() : nullptr);
            const int key = m_nextKey++;
            c->setKey(key);
            m_conns.emplace(key, c);
            c->begin(std::make_unique<Intake>(m_opt, m_handler, std::make_shared<Responder>(c), peer), &m_conns);
        }
    }

    void shutdown()   // on the loop thread, last thing before it stops
    {
        while (!m_conns.empty()) m_conns.begin()->second->close();
        Socket::close(m_listener);
    }

    const HttpServer::Options &m_opt;
    const HttpServer::Handler &m_handler;
    std::unique_ptr<tls::ServerContext> m_tls;   // null for plain HTTP
    EventLoop m_loop;
    std::shared_ptr<Gate> m_gate = std::make_shared<Gate>();
    std::map<int, std::shared_ptr<StdConnection>> m_conns;
    int m_nextKey = 0;
    int m_listener = -1;
    std::atomic<std::uint16_t> m_port{0};
    std::thread m_thread;
};

} // namespace

std::unique_ptr<Transport> StdTransport::make(const HttpServer::Options &o, const HttpServer::Handler &h)
{
    return std::make_unique<StdServer>(o, h);
}

} // namespace updraft::http
