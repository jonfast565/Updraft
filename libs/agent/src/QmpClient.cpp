#include "updraft/agent/QmpClient.h"

#include <chrono>

#ifndef _WIN32
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace updraft::agent
{

using base::Json;

bool QmpClient::read(std::string_view line, Answer* out)
{
    const auto said = Json::parse(line);

    if (!said || !said->isObject())
    {
        return false;
    }

    if (said->contains("return"))
    {
        *out =
        {
            Answer::Said,
            (*said)["return"],
            {}
        };

        return true;
    }

    if (!said->contains("error"))
    {
        return false;
    }

    const std::string why = (*said)["error"]["desc"].asString();
    *out =
    {
        Answer::Said,
        {},
        why.empty() ? "QEMU refused" : why
    };

    return true;
}

#ifdef _WIN32

bool QmpClient::fits(const std::string&)
{
    return false;
}

QmpClient::Answer QmpClient::ask(const std::string&, const std::string&, const Json&)
{
    return { Answer::Silent, {}, "not on Windows" };
}

#else

bool QmpClient::fits(const std::string& socket)
{
    return socket.size() < sizeof(sockaddr_un{}.sun_path);
}

namespace
{

class Wire
{
public:
    Wire()
        : m_until(Clock::now() + std::chrono::milliseconds(QmpClient::kTimeoutMs))
    {}

    ~Wire()
    {
        if (m_fd >= 0)
        {
            ::close(m_fd);
        }
    }

    Wire(const Wire&) = delete;
    Wire& operator=(const Wire&) = delete;

    // 0 or errno
    int open(const std::string& path)
    {
        sockaddr_un to{};
        to.sun_family = AF_UNIX;
        std::memcpy(to.sun_path, path.c_str(), path.size() + 1);
        m_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);

        if (m_fd < 0)
        {
            return errno;
        }

        ::fcntl(m_fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
        const int one = 1;
        ::setsockopt(m_fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif

        if (::connect(m_fd, reinterpret_cast<const sockaddr*>(&to), sizeof to) != 0)
        {
            return errno;
        }

        ::fcntl(m_fd, F_SETFL, ::fcntl(m_fd, F_GETFL) | O_NONBLOCK);
        return 0;
    }

    bool send(std::string_view text)
    {
#ifdef MSG_NOSIGNAL
        constexpr int flags = MSG_NOSIGNAL;
#else
        constexpr int flags = 0;
#endif

        while (!text.empty())
        {
            if (!ready(POLLOUT))
            {
                return false;
            }

            const ssize_t n = ::send(m_fd, text.data(), text.size(), flags);

            if (n < 0 && (errno == EINTR || errno == EAGAIN))
            {
                continue;
            }

            if (n <= 0)
            {
                return false;
            }

            text.remove_prefix(std::size_t(n));
        }

        return true;
    }

    bool line(std::string* out)
    {
        for (;;)
        {
            if (const std::size_t end = m_in.find('\n'); end != std::string::npos)
            {
                *out = m_in.substr(0, end);
                m_in.erase(0, end + 1);
                return true;
            }

            char some[4096];

            if (m_in.size() > QmpClient::kMaxLine || !ready(POLLIN))
            {
                return false;
            }

            const ssize_t n = ::recv(m_fd, some, sizeof some, 0);

            if (n < 0 && (errno == EINTR || errno == EAGAIN))
            {
                continue;
            }

            if (n <= 0)
            {
                return false;
            }

            m_in.append(some, std::size_t(n));
        }
    }

    bool answer(QmpClient::Answer* out)
    {
        std::string said;
        while (line(&said))
        {
            if (QmpClient::read(said, out))
            {
                return true;
            }
        }

        return false;
    }

private:
    using Clock = std::chrono::steady_clock;

    bool ready(short what) const
    {
        for (;;)
        {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(m_until - Clock::now()).count();
            pollfd p{ m_fd, what, 0 };
            const int n = left > 0 ? ::poll(&p, 1, int(left)) : 0;
            if (n >= 0 || errno != EINTR)
            {
                return n > 0;
            }
        }
    }

    int m_fd = -1;
    std::string m_in;
    Clock::time_point m_until; // for all of it: events that never end don't keep it waiting
};

} // namespace

QmpClient::Answer QmpClient::ask(const std::string& socket, const std::string& command, const Json& arguments)
{
    if (!fits(socket))
    {
        return { Answer::Silent, {}, "the control socket's path is too long" };
    }

    Wire wire;

    if (const int why = wire.open(socket); why != 0)
    {
        return { why == ENOENT || why == ECONNREFUSED ? Answer::Gone : Answer::Silent, {}, std::strerror(why) };
    }

    Answer hello, out;

    if (!wire.send("{\"execute\":\"qmp_capabilities\"}\n") || !wire.answer(&hello) || !hello.error.empty())
    {
        return { Answer::Silent, {}, "QEMU did not answer" };
    }

    Json ask = Json().set("execute", command);

    if (arguments.isObject())
    {
        ask.set("arguments", arguments);
    }

    if (!wire.send(ask.dump() + "\n") || !wire.answer(&out))
    {
        return { Answer::Silent, {}, "QEMU did not answer" };
    }

    return out;
}

#endif

} // namespace updraft::agent
