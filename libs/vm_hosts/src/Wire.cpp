#include "Wire.h"

#include "updraft/vm_hosts/QmpClient.h"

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

namespace updraft::vm_hosts
{

#ifndef _WIN32
int Wire::open(const std::string& path)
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

bool Wire::send(std::string_view text)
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

bool Wire::line(std::string* out)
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

bool Wire::answer(QmpClient::Answer* out)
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

bool Wire::ready(short what) const
{
    for (;;)
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(m_until - Clock::now()).count();
        pollfd otherPoll{ m_fd, what, 0 };
        const int n = left > 0 ? ::poll(&otherPoll, 1, int(left)) : 0;
        if (n >= 0 || errno != EINTR)
        {
            return n > 0;
        }
    }
}

#endif

} // namespace updraft::vm_hosts
