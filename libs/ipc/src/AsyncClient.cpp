#include "updraft/ipc/AsyncClient.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/Server.h"
#include "updraft/ipc/ServerCheck.h"

#include <algorithm>
#include <chrono>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace updraft::ipc
{

// The platform connection: it reads and writes without blocking, and calls `ready` (a mask of io::Reactor::Events)
// when it may have bytes to read, or room to write while want(true) is in force.
class AsyncClient::Channel
{
public:
    enum class Io
    {
        Data,
        Again,
        Closed
    };
    using Ready = std::function<void(int ready)>;

    ~Channel()
    {
        stop();
        close();
    }

    static std::unique_ptr<Channel> open(const std::string& name, std::string* err);
    void start(io::Reactor& reactor, Ready ready);
    void want(bool write);
    void stop();
    std::intptr_t handle() const;
    Io read(std::string* out);
    long write(std::string_view data); // bytes taken; -1: the connection is gone

private:
    void close();
    io::Reactor* m_reactor = nullptr;
    Ready m_ready;
#ifdef _WIN32
    void poll();
    HANDLE m_h = INVALID_HANDLE_VALUE;
    io::Scheduler::TimerId m_timer = 0;
    bool m_wantWrite = false;
#else
    int m_fd = -1;
    io::Reactor::Id m_watch = 0;
#endif
};

#ifdef _WIN32
std::unique_ptr<AsyncClient::Channel> AsyncClient::Channel::open(const std::string& name, std::string* err)
{
    const std::string path = "\\\\.\\pipe\\" + name;
    HANDLE h = CreateFileA(path.c_str(), Client::kPipeAccess, 0, nullptr, OPEN_EXISTING,
                           SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);

    if (h == INVALID_HANDLE_VALUE)
    {
        const bool denied = GetLastError() == ERROR_ACCESS_DENIED;
        if (err)
        {
            *err = denied ? "access to " + path + " was refused: update the agent and this program to the same version"
                          : "cannot open " + path;
        }

        return nullptr;
    }

    DWORD mode = PIPE_READMODE_BYTE | PIPE_NOWAIT; // reads and writes return at once
    SetNamedPipeHandleState(h, &mode, nullptr, nullptr);
    auto ch = std::make_unique<Channel>();
    ch->m_h = h;
    return ch;
}

std::intptr_t AsyncClient::Channel::handle() const
{
    return reinterpret_cast<std::intptr_t>(m_h);
}

void AsyncClient::Channel::start(io::Reactor& reactor, Ready ready)
{
    m_reactor = &reactor;
    m_ready = std::move(ready);
    m_timer = m_reactor->after(std::chrono::milliseconds(0),
                               [this]
                               {
                                   poll();
                               });
}

// A pipe has no readiness to wait for here: look again in a moment, as ipc::Server does.
void AsyncClient::Channel::poll()
{
    m_timer = m_reactor->after(std::chrono::milliseconds(10),
                               [this]
                               {
                                   poll();
                               });
    DWORD avail = 0;
    const bool open = PeekNamedPipe(m_h, nullptr, 0, nullptr, &avail, nullptr);
    const int ready = (!open || avail > 0 ? io::Reactor::Read : 0) | (m_wantWrite ? io::Reactor::Write : 0);

    if (!ready)
    {
        return;
    }

    const Ready f = m_ready; // a copy: f may destroy this channel
    f(ready);
}

void AsyncClient::Channel::want(bool write)
{
    m_wantWrite = write;
}

void AsyncClient::Channel::stop()
{
    if (m_reactor && m_timer)
    {
        m_reactor->cancel(m_timer);
    }

    m_timer = 0;
}

AsyncClient::Channel::Io AsyncClient::Channel::read(std::string* out)
{
    DWORD avail = 0;

    if (!PeekNamedPipe(m_h, nullptr, 0, nullptr, &avail, nullptr))
    {
        return Io::Closed;
    }

    if (avail == 0)
    {
        return Io::Again;
    }

    std::string buf(std::min<DWORD>(avail, 64 * 1024), '\0');
    DWORD n = 0;

    if (!ReadFile(m_h, buf.data(), DWORD(buf.size()), &n, nullptr) || n == 0)
    {
        return Io::Closed;
    }

    out->append(buf.data(), n);
    return Io::Data;
}

long AsyncClient::Channel::write(std::string_view data)
{
    // a non-blocking write larger than the pipe's buffer (64 KiB, as ipc::Server makes it) takes nothing: write a piece
    const DWORD piece = DWORD(std::min<std::size_t>(data.size(), 64 * 1024));
    DWORD n = 0;

    if (!WriteFile(m_h, data.data(), piece, &n, nullptr))
    {
        return GetLastError() == ERROR_NO_DATA ? -1 : 0;
    }

    return long(n);
}

void AsyncClient::Channel::close()
{
    if (m_h != INVALID_HANDLE_VALUE)
    {
        CloseHandle(m_h);
    }

    m_h = INVALID_HANDLE_VALUE;
}
#else
std::unique_ptr<AsyncClient::Channel> AsyncClient::Channel::open(const std::string& name, std::string* err)
{
    const std::string path = Client::socketPath(name);
    sockaddr_un addr{};

    if (path.size() >= sizeof addr.sun_path)
    {
        if (err)
        {
            *err = "socket path too long: " + path;
        }

        return nullptr;
    }

    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    auto ch = std::make_unique<Channel>();
    ch->m_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);

    if (ch->m_fd >= 0)
    {
        ::fcntl(ch->m_fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
        const int one = 1;
        ::setsockopt(ch->m_fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    }

    if (ch->m_fd < 0 || ::connect(ch->m_fd, reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0)
    {
        if (err)
        {
            *err = "cannot connect to " + path + ": " + std::strerror(errno);
        }

        return nullptr;
    }

    ::fcntl(ch->m_fd, F_SETFL, ::fcntl(ch->m_fd, F_GETFL) | O_NONBLOCK);
    return ch;
}

std::intptr_t AsyncClient::Channel::handle() const
{
    return m_fd;
}

void AsyncClient::Channel::start(io::Reactor& reactor, Ready ready)
{
    m_reactor = &reactor;
    m_ready = std::move(ready);
    m_watch = m_reactor->watch(m_fd, io::Reactor::Read,
                               [this](int r)
                               {
                                   const Ready f = m_ready;
                                   f(r);
                               }); // a copy: f may destroy us
}

void AsyncClient::Channel::want(bool write)
{
    if (m_watch)
    {
        m_reactor->modify(m_watch, io::Reactor::Read | (write ? io::Reactor::Write : 0));
    }
}

void AsyncClient::Channel::stop()
{
    if (m_reactor && m_watch)
    {
        m_reactor->unwatch(m_watch);
    }

    m_watch = 0;
}

AsyncClient::Channel::Io AsyncClient::Channel::read(std::string* out)
{
    char buf[64 * 1024];
    ssize_t n;

    while ((n = ::recv(m_fd, buf, sizeof buf, 0)) < 0 && errno == EINTR)
    {
    }

    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
    {
        return Io::Again;
    }

    if (n <= 0)
    {
        return Io::Closed;
    }

    out->append(buf, std::size_t(n));
    return Io::Data;
}

long AsyncClient::Channel::write(std::string_view data)
{
#ifdef MSG_NOSIGNAL
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif
    ssize_t n;

    while ((n = ::send(m_fd, data.data(), data.size(), flags)) < 0 && errno == EINTR)
    {
    }

    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
    {
        return 0;
    }

    return n < 0 ? -1 : long(n);
}

void AsyncClient::Channel::close()
{
    if (m_fd >= 0)
    {
        ::close(m_fd);
    }

    m_fd = -1;
}
#endif

AsyncClient::AsyncClient(io::Reactor& reactor)
    : m_reactor(reactor)
{}

AsyncClient::~AsyncClient() = default; // pending calls are dropped unanswered

bool AsyncClient::connect(const std::string& name, std::string* err)
{
    close();
    m_channel = Channel::open(name, err);

    if (!m_channel)
    {
        return false;
    }

    m_server = m_serverOf(m_channel->handle());

    if (const std::string why = ServerCheck::refusal(name, m_server); !why.empty())
    {
        m_channel.reset();

        if (err)
        {
            *err = why;
        }

        return false;
    }

    m_lines = {};
    m_channel->start(m_reactor,
                     [this](int ready)
                     {
                         const std::weak_ptr<bool> alive = m_alive;

                         if (ready & io::Reactor::Write)
                         {
                             writable();
                         }

                         if (!alive.expired() && (ready & io::Reactor::Read))
                         {
                             readable();
                         }
                     });
    return true;
}

void AsyncClient::close()
{
    m_channel.reset();
    m_out.clear();
    failPending();
}

void AsyncClient::call(const std::string& method, const base::Json& params, ReplyFn done)
{
    if (!m_channel || m_out.size() > Server::kMaxQueued)
    {
        m_reactor.post(
            [done = std::move(done)]
            {
                done(Reply::fail("connection closed"));
            }); // never inside call()
        return;
    }

    const std::int64_t id = m_nextId++;
    m_pending.emplace(id, std::move(done));
    m_out += Protocol::request(id, method, params);
    writable();
}

void AsyncClient::writable()
{
    while (m_channel && !m_out.empty())
    {
        const long n = m_channel->write(m_out);

        if (n < 0)
        {
            return lost();
        }

        if (n == 0)
        {
            break;
        }

        m_out.erase(0, std::size_t(n));
    }

    if (m_channel)
    {
        m_channel->want(!m_out.empty());
    }
}

void AsyncClient::readable()
{
    std::string bytes;
    Channel::Io r;

    while ((r = m_channel->read(&bytes)) == Channel::Io::Data)
    {
    }

    std::vector<std::string> lines;
    const bool fits = m_lines.feed(bytes, &lines);

    const std::weak_ptr<bool> alive = m_alive;
    for (const std::string& l : lines)
    {
        dispatch(l);

        if (alive.expired() || !m_channel)
        {
            return; // a callback closed or destroyed the client
        }
    }

    if (!fits || r == Channel::Io::Closed)
    {
        lost();
    }
}

void AsyncClient::dispatch(const std::string& line)
{
    Incoming in = Protocol::parseIncoming(line);

    if (in.kind == Incoming::Kind::Event && m_onEvent)
    {
        return m_onEvent(in.event, in.params);
    }

    if (in.kind != Incoming::Kind::Response)
    {
        return;
    }

    const auto it = m_pending.find(in.id);

    if (it == m_pending.end())
    {
        return;
    }

    ReplyFn done = std::move(it->second);
    m_pending.erase(it);
    done(std::move(in.reply));
}

void AsyncClient::lost()
{
    m_channel.reset();
    m_out.clear();
    const std::weak_ptr<bool> alive = m_alive;
    failPending();

    if (!alive.expired() && m_onClosed)
    {
        m_onClosed();
    }
}

void AsyncClient::failPending()
{
    auto pending = std::move(m_pending);
    m_pending.clear();

    const std::weak_ptr<bool> alive = m_alive;
    for (auto& [id, done] : pending)
    {
        done(Reply::fail("connection closed"));

        if (alive.expired())
        {
            return;
        }
    }
}

} // namespace updraft::ipc
