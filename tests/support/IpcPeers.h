#pragma once
// Peers of an ipc::Server under test that serves on the suite's own loop: IpcSession makes calls the way a client app
// does (ipc::AsyncClient) and waits for each answer by running the loop; LocalSocket is a raw peer that writes what it
// likes, without blocking, for the misbehaving cases.
#include "Test.h"
#include "updraft/ipc/AsyncClient.h"
#include "updraft/ipc/Client.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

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

namespace updraft::test
{

class IpcSession
{
public:
    using Params = std::initializer_list<std::pair<std::string, base::Json>>;

    explicit IpcSession(io::Reactor& reactor)
        : m_client(reactor)
    {
        m_client.onEvent(
            [this](const std::string& name, const base::Json&)
            {
                m_events.push_back(name);
            });
    }

    bool connectTo(const std::string& name) { return m_client.connect(name, &m_error); }

    const std::string& error() const { return m_error; }

    ipc::Reply callSync(const std::string& method, Params params = {}, int timeoutMs = 10000)
    {
        base::Json p = base::Json::Object();

        for (const auto& [k, v] : params)
        {
            p.set(k, v);
        }

        auto out = std::make_shared<std::optional<ipc::Reply>>(); // outlives a call that times out
        m_client.call(method, p,
                      [out](ipc::Reply r)
                      {
                          *out = std::move(r);
                      });
        (void)Wait::waitFor(
            [&]
            {
                return out->has_value();
            },
            timeoutMs);
        return out->has_value() ? **out : ipc::Reply::fail("timed out");
    }

    // Whether an event of that name has come.
    bool heard(const std::string& name) const
    {
        return std::find(m_events.begin(), m_events.end(), name) != m_events.end();
    }

private:
    ipc::AsyncClient m_client;
    std::vector<std::string> m_events;
    std::string m_error;
};

class LocalSocket
{
public:
    LocalSocket() = default;
    LocalSocket(const LocalSocket&) = delete;
    LocalSocket& operator=(const LocalSocket&) = delete;

    ~LocalSocket() { close(); }

    bool connectTo(const std::string& name);
    bool connected() const;

    // Queues data; it goes as the peer takes it, from here and from waitForBytesWritten.
    void write(std::string_view data)
    {
        m_out.append(data);
        flush();
    }

    // Runs the suite's loop (where the server reads) until the queue is sent, the peer goes or ms pass.
    bool waitForBytesWritten(int ms)
    {
        (void)Wait::waitFor(
            [&]
            {
                return !flush() || m_out.empty();
            },
            ms);
        return m_out.empty();
    }

private:
    bool flush(); // sends what the peer takes now; false once the peer has gone
    void close();
    std::string m_out;
#ifdef _WIN32
    HANDLE m_h = INVALID_HANDLE_VALUE;
#else
    int m_fd = -1;
#endif
};

#ifdef _WIN32
inline bool LocalSocket::connectTo(const std::string& name)
{
    m_h =
        CreateFileA(("\\\\.\\pipe\\" + name).c_str(), ipc::Client::kPipeAccess, 0, nullptr, OPEN_EXISTING, 0, nullptr);

    DWORD mode = PIPE_READMODE_BYTE | PIPE_NOWAIT;
    if (m_h != INVALID_HANDLE_VALUE)
    {
        SetNamedPipeHandleState(m_h, &mode, nullptr, nullptr);
    }

    return m_h != INVALID_HANDLE_VALUE;
}

inline bool LocalSocket::connected() const
{
    DWORD avail = 0;
    return m_h != INVALID_HANDLE_VALUE && PeekNamedPipe(m_h, nullptr, 0, nullptr, &avail, nullptr);
}

// In pieces of at most 64 KiB: a non-blocking write larger than the pipe's buffer writes nothing at all.
inline bool LocalSocket::flush()
{
    if (m_h == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    while (!m_out.empty())
    {
        DWORD n = 0;

        const DWORD piece = DWORD(std::min<std::size_t>(m_out.size(), 64 * 1024));
        if (!WriteFile(m_h, m_out.data(), piece, &n, nullptr))
        {
            const DWORD e = GetLastError();
            if (e == ERROR_NO_DATA || e == ERROR_BROKEN_PIPE || e == ERROR_PIPE_NOT_CONNECTED)
            {
                close();
                return false;
            }

            return true;
        }

        if (n == 0)
        {
            return true; // the buffer is full: the rest goes later
        }

        m_out.erase(0, n);
    }

    return true;
}

inline void LocalSocket::close()
{
    if (m_h != INVALID_HANDLE_VALUE)
    {
        CloseHandle(m_h);
    }

    m_h = INVALID_HANDLE_VALUE;
}
#else
inline bool LocalSocket::connectTo(const std::string& name)
{
    const std::string path = ipc::Client::socketPath(name);
    sockaddr_un a{};

    if (path.size() >= sizeof a.sun_path)
    {
        return false;
    }

    a.sun_family = AF_UNIX;
    std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
    m_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);

#ifdef SO_NOSIGPIPE
    const int one = 1;
    if (m_fd >= 0)
    {
        ::setsockopt(m_fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
    }
#endif

    if (m_fd < 0 || ::connect(m_fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0)
    {
        close();
        return false;
    }

    ::fcntl(m_fd, F_SETFL, ::fcntl(m_fd, F_GETFL) | O_NONBLOCK);
    return true;
}

inline bool LocalSocket::connected() const
{
    if (m_fd < 0)
    {
        return false;
    }

    char c;
    const ssize_t n = ::recv(m_fd, &c, 1, MSG_PEEK);
    return n > 0 || (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR));
}

inline bool LocalSocket::flush()
{
#ifdef MSG_NOSIGNAL
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif

    while (m_fd >= 0 && !m_out.empty())
    {
        const ssize_t n = ::send(m_fd, m_out.data(), m_out.size(), flags);
        if (n > 0)
        {
            m_out.erase(0, std::size_t(n));
            continue;
        }

        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
        {
            close();
        }

        break;
    }

    return m_fd >= 0;
}

inline void LocalSocket::close()
{
    if (m_fd >= 0)
    {
        ::close(m_fd);
    }

    m_fd = -1;
}
#endif

} // namespace updraft::test
