#include "updraft/ipc/Client.h"

#include "updraft/ipc/Incoming.h"
#include "updraft/ipc/Protocol.h"
#include "updraft/ipc/ServerCheck.h"

#include <chrono>
#include <cstdlib>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <cstring>
#include <algorithm>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace updraft::ipc
{

using Clock = std::chrono::steady_clock;

int Client::remaining(Clock::time_point end)
{
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count();

    return left > 0 ? int(left) : 0;
}

#ifdef _WIN32
// A byte-mode pipe client; reads poll PeekNamedPipe, since the calls here block anyway.
class Client::Channel
{
public:
    explicit Channel(HANDLE h)
        : m_h(h)
    {}

    std::intptr_t handle() const { return reinterpret_cast<std::intptr_t>(m_h); }

    ~Channel() { CloseHandle(m_h); }

    static std::unique_ptr<Channel> open(const std::string& name, int timeoutMs, std::string* err)
    {
        const std::string path = "\\\\.\\pipe\\" + name;
        const auto end = Clock::now() + std::chrono::milliseconds(timeoutMs);
        for (;;)
        {
            HANDLE pipe = CreateFileA(path.c_str(), kPipeAccess, 0, nullptr, OPEN_EXISTING,
                                      SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
            if (pipe != INVALID_HANDLE_VALUE)
            {
                return std::make_unique<Channel>(pipe);
            }

            if (GetLastError() == ERROR_ACCESS_DENIED)
            {
                return refused(
                    err,
                    "access to " + path +
                        " was refused: update the agent and this program to the same version, or run it as the agent's user");
            }

            if (GetLastError() == ERROR_PIPE_BUSY && WaitNamedPipeA(path.c_str(), DWORD(remaining(end))) &&
                remaining(end) != 0)
            {
                continue;
            }

            return refused(err, "cannot open " + path);
        }
    }

    bool write(std::string_view data)
    {
        DWORD n = 0;

        return WriteFile(m_h, data.data(), DWORD(data.size()), &n, nullptr) && n == data.size();
    }

    Read read(std::string* out, int timeoutMs)
    {
        const auto end = Clock::now() + std::chrono::milliseconds(timeoutMs < 0 ? 24 * 3600 * 1000 : timeoutMs);
        for (;;)
        {
            DWORD avail = 0;

            if (!PeekNamedPipe(m_h, nullptr, 0, nullptr, &avail, nullptr))
            {
                return Read::Closed;
            }

            if (avail > 0)
            {
                return take(avail, out);
            }

            if (remaining(end) == 0)
            {
                return Read::TimedOut;
            }

            Sleep(5);
        }
    }

private:
    static std::unique_ptr<Channel> refused(std::string* err, const std::string& why)
    {
        if (err)
        {
            *err = why;
        }

        return nullptr;
    }

    Read take(DWORD avail, std::string* out)
    {
        std::string buf(std::min<DWORD>(avail, 64 * 1024), '\0');
        DWORD n = 0;

        if (!ReadFile(m_h, buf.data(), DWORD(buf.size()), &n, nullptr) || n == 0)
        {
            return Read::Closed;
        }

        out->assign(buf.data(), n);
        return Read::Data;
    }

    HANDLE m_h;
};
#else
class Client::Channel
{
public:
    explicit Channel(int fd)
        : m_fd(fd)
    {}

    std::intptr_t handle() const { return m_fd; }

    ~Channel() { ::close(m_fd); }

    static std::unique_ptr<Channel> open(const std::string& name, int, std::string* err)
    {
        const std::string path = socketPath(name);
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

        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);

        if (fd < 0)
        {
            return fail(err, path);
        }

        auto ch = std::make_unique<Channel>(fd);

        ::fcntl(fd, F_SETFD, FD_CLOEXEC);

#ifdef SO_NOSIGPIPE
        const int one = 1;

        ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif

        if (::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0)
        {
            return fail(err, path);
        }

        return ch;
    }

    bool write(std::string_view data)
    {
#ifdef MSG_NOSIGNAL
        constexpr int flags = MSG_NOSIGNAL;
#else
        constexpr int flags = 0;
#endif

        while (!data.empty())
        {
            const ssize_t n = ::send(m_fd, data.data(), data.size(), flags);

            if (n < 0 && errno == EINTR)
            {
                continue;
            }

            if (n <= 0)
            {
                return false;
            }

            data.remove_prefix(std::size_t(n));
        }

        return true;
    }

    Read read(std::string* out, int timeoutMs)
    {
        pollfd otherPoll{ m_fd, POLLIN, 0 };
        int r;

        while ((r = ::poll(&otherPoll, 1, timeoutMs)) < 0 && errno == EINTR)
        {
        }

        if (r == 0)
        {
            return Read::TimedOut;
        }

        char buf[64 * 1024];
        ssize_t n;

        while ((n = ::recv(m_fd, buf, sizeof buf, 0)) < 0 && errno == EINTR)
        {
        }

        if (n <= 0)
        {
            return Read::Closed;
        }

        out->assign(buf, std::size_t(n));
        return Read::Data;
    }

private:
    static std::unique_ptr<Channel> fail(std::string* err, const std::string& path)
    {
        if (err)
        {
            *err = "cannot connect to " + path + ": " + std::strerror(errno);
        }

        return nullptr;
    }

    int m_fd;
};
#endif

Client::Client() = default;
Client::~Client() = default;

std::string Client::socketPath(const std::string& name)
{
    if (!name.empty() && name.front() == '/')
    {
        return name;
    }

    const char* tmp = std::getenv("TMPDIR");
    std::string dir = tmp && *tmp ? tmp : "/tmp";

    while (dir.size() > 1 && dir.back() == '/')
    {
        dir.pop_back();
    }

    return dir + "/" + name;
}

bool Client::connect(const std::string& name, int timeoutMs, std::string* err)
{
    m_channel = Channel::open(name, timeoutMs, err);
    m_lines = {};

    if (!m_channel)
    {
        return false;
    }

    const std::string why = ServerCheck::refusal(name, m_serverOf(m_channel->handle()));

    if (why.empty())
    {
        return true;
    }

    m_channel.reset(); // nothing was sent to it, and nothing it says is read

    if (err)
    {
        *err = why;
    }

    return false;
}

bool Client::connected() const
{
    return m_channel != nullptr;
}

Client::Read Client::readSome(int timeoutMs)
{
    std::string bytes;

    const Read read = m_channel->read(&bytes, timeoutMs);
    if (read != Read::Data)
    {
        return read;
    }

    std::vector<std::string> lines;

    if (!m_lines.feed(bytes, &lines))
    {
        return Read::Closed; // over-long line: drop the connection
    }

    for (const std::string& l : lines)
    {
        dispatch(l);
    }

    return Read::Data;
}

void Client::dispatch(const std::string& line)
{
    Incoming in = Protocol::parseIncoming(line);

    if (in.kind == Incoming::Kind::Event && m_onEvent)
    {
        m_onEvent(in.event, in.params);
    }

    if (in.kind == Incoming::Kind::Response && in.id == m_waitingFor)
    {
        m_answer = std::move(in.reply);
    }
}

Reply Client::call(const std::string& method, const base::Json& params, int timeoutMs)
{
    if (!m_channel)
    {
        return Reply::fail("connection closed");
    }

    m_waitingFor = m_nextId++;
    m_answer.reset();

    if (!m_channel->write(Protocol::request(m_waitingFor, method, params)))
    {
        m_channel.reset();
        return Reply::fail("connection closed");
    }

    const auto end = Clock::now() + std::chrono::milliseconds(timeoutMs);
    while (!m_answer)
    {
        const Read read = readSome(remaining(end));

        if (read == Read::Closed)
        {
            m_channel.reset();
            return Reply::fail("connection closed");
        }

        if (read == Read::TimedOut)
        {
            return Reply::fail("timed out");
        }
    }

    m_waitingFor = -1;
    return std::move(*m_answer);
}

Client::Wait Client::wait(const std::function<bool()>& done, int timeoutMs)
{
    const auto end = Clock::now() + std::chrono::milliseconds(timeoutMs < 0 ? 0 : timeoutMs);
    while (!done())
    {
        if (!m_channel)
        {
            return Wait::Closed;
        }

        const Read read = readSome(timeoutMs < 0 ? -1 : remaining(end));

        if (read == Read::Closed)
        {
            m_channel.reset();
            return Wait::Closed;
        }

        if (read == Read::TimedOut)
        {
            return Wait::TimedOut;
        }
    }

    return Wait::Done;
}

} // namespace updraft::ipc
