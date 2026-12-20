#include "TestHttpServer.h"

#include <array>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace updraft::test {

namespace {
constexpr std::size_t kMaxBody = std::size_t(512) << 20;

void prepare(int fd)
{
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    const int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}

std::string lower(std::string s)
{
    for (char &c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif
} // namespace

std::string TestHttpServer::Request::header(const std::string &name) const
{
    const auto it = headers.find(name);
    return it == headers.end() ? std::string() : it->second;
}

std::string TestHttpServer::statusLine(int status)
{
    static const std::map<int, const char *> reasons = {
        {100, "Continue"}, {200, "OK"}, {201, "Created"}, {204, "No Content"}, {206, "Partial Content"}, {301, "Moved Permanently"},
        {302, "Found"}, {304, "Not Modified"}, {400, "Bad Request"}, {401, "Unauthorized"}, {403, "Forbidden"},
        {404, "Not Found"}, {409, "Conflict"}, {413, "Payload Too Large"}, {416, "Range Not Satisfiable"},
        {422, "Unprocessable Entity"}, {500, "Internal Server Error"}, {503, "Service Unavailable"}};
    const auto it = reasons.find(status);
    return "HTTP/1.1 " + std::to_string(status) + ' ' + (it == reasons.end() ? "Status" : it->second) + "\r\n";
}

TestHttpServer::~TestHttpServer()
{
    m_loop.post([this] {
        for (auto &[fd, c] : m_connections) {
            m_loop.unwatch(c->m_watch);
            ::close(fd);
            c->m_fd = -1;
        }
        m_connections.clear();
        if (m_listen >= 0) {
            m_loop.unwatch(m_listenWatch);
            ::close(m_listen);
        }
        m_loop.stop();
    });
    if (m_thread.joinable()) m_thread.join();
}

bool TestHttpServer::start()
{
    m_listen = int(::socket(AF_INET, SOCK_STREAM, 0));
    if (m_listen < 0) return false;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof a;
    if (::bind(m_listen, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 || ::listen(m_listen, 128) != 0 ||
        ::getsockname(m_listen, reinterpret_cast<sockaddr *>(&a), &len) != 0) {
        ::close(m_listen);
        m_listen = -1;
        return false;
    }
    prepare(m_listen);
    m_port = ntohs(a.sin_port);
    m_listenWatch = m_loop.watch(m_listen, io::Reactor::Read, [this](int) { onAccept(); });
    m_thread = std::thread([this] { m_loop.run(); });
    return true;
}

void TestHttpServer::onAccept()
{
    for (;;) {
        const int fd = int(::accept(m_listen, nullptr, nullptr));
        if (fd < 0) return;
        prepare(fd);
        std::shared_ptr<Connection> c(new Connection(*this, fd));
        c->m_watch = m_loop.watch(fd, io::Reactor::Read, [c](int events) { c->onEvents(events); });
        m_connections[fd] = c;
    }
}

void TestHttpServer::drop(int fd)
{
    const auto it = m_connections.find(fd);
    if (it == m_connections.end()) return;
    const std::shared_ptr<Connection> keep = it->second;   // the watcher callback may be what is running
    m_loop.unwatch(keep->m_watch);
    ::close(fd);
    keep->m_fd = -1;
    m_connections.erase(it);
}

void TestHttpServer::Connection::onEvents(int events)
{
    if (events & io::Reactor::Write) flush();
    if (m_fd >= 0 && (events & io::Reactor::Read)) readSome();
}

void TestHttpServer::Connection::readSome()
{
    std::array<char, 64 * 1024> buf;
    for (;;) {
        const auto n = ::recv(m_fd, buf.data(), buf.size(), 0);
        if (n > 0) {
            if (!m_dispatched) m_in.append(buf.data(), std::size_t(n));
            continue;
        }
        if (n < 0 && wouldBlock()) break;
        m_server.drop(m_fd);   // the client closed (or failed): so is this end
        return;
    }
    if (!m_dispatched) dispatch();
}

void TestHttpServer::Connection::dispatch()
{
    http::Request parsed;
    std::string why;
    const auto state = http::RequestParser::parse(m_in, kMaxBody, &parsed, &why);
    if (state == http::RequestParser::State::Incomplete) {
        const auto end = m_in.find("\r\n\r\n");
        if (!m_continued && end != std::string::npos &&
            lower(m_in.substr(0, end)).find("\nexpect: 100-continue") != std::string::npos) {
            m_continued = true;
            write(statusLine(100) + "\r\n");
        }
        return;
    }
    m_dispatched = true;
    if (state != http::RequestParser::State::Complete) {
        write(statusLine(state == http::RequestParser::State::TooLarge ? 413 : 400) + "Content-Length: 0\r\nConnection: close\r\n\r\n");
        close();
        return;
    }
    Request req{parsed.method, {}, parsed.headers, parsed.body};
    const auto sp1 = m_in.find(' '), sp2 = m_in.find(' ', sp1 + 1);
    req.target = m_in.substr(sp1 + 1, sp2 - sp1 - 1);
    m_in.clear();
    std::lock_guard lock(m_server.m_mutex);
    m_server.m_handler(m_server.m_connections.at(m_fd), req);
}

void TestHttpServer::Connection::write(std::string_view bytes)
{
    if (m_fd < 0 || m_closing) return;
    m_out.append(bytes);
    flush();
}

void TestHttpServer::Connection::flush()
{
    while (m_fd >= 0 && !m_out.empty()) {
        const auto n = ::send(m_fd, m_out.data(), m_out.size(), kSendFlags);
        if (n < 0 && wouldBlock()) break;
        if (n < 0) {
            m_server.drop(m_fd);
            return;
        }
        m_out.erase(0, std::size_t(n));
    }
    if (m_fd < 0) return;
    if (m_out.empty() && m_closing) {
        shut();
        return;
    }
    m_server.m_loop.modify(m_watch, io::Reactor::Read | (m_out.empty() ? 0 : io::Reactor::Write));
}

void TestHttpServer::Connection::close()
{
    if (m_fd < 0 || m_closing) return;
    m_closing = true;
    flush();
}

// FIN, then wait for the client to close its end (readSome sees EOF and drops the connection): closing at once could
// reset the connection and lose bytes the client has not read yet.
void TestHttpServer::Connection::shut()
{
    ::shutdown(m_fd, SHUT_WR);
    m_server.m_loop.modify(m_watch, io::Reactor::Read);
    m_dispatched = true;
}

void TestHttpServer::Connection::after(std::chrono::milliseconds delay, std::function<void()> fn)
{
    std::weak_ptr<Connection> self = m_server.m_connections.count(m_fd) ? m_server.m_connections.at(m_fd) : nullptr;
    m_server.m_loop.after(delay, [self, fn = std::move(fn), &mutex = m_server.m_mutex] {
        const auto c = self.lock();
        if (!c || !c->isOpen()) return;
        std::lock_guard lock(mutex);
        fn();
    });
}

} // namespace updraft::test
