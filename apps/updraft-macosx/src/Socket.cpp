#include "Socket.h"

#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstddef>
#include <cstdio>

namespace updraft::macosx
{

Socket::Socket(int family, int patience)
    : m_s(socket(family, SOCK_STREAM, 0)),
      m_patience(patience)
{
    const int on = 1;

    if (m_s < 0)
    {
        return;
    }

    setsockopt(m_s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
    fcntl(m_s, F_SETFD, FD_CLOEXEC);
    fcntl(m_s, F_SETFL, O_NONBLOCK);
}

bool Socket::connect(const addrinfo& to)
{
    if (m_s < 0 || m_s >= FD_SETSIZE)
    {
        return false;
    }

    if (::connect(m_s, to.ai_addr, to.ai_addrlen) == 0)
    {
        return true;
    }

    int failed = 0;
    socklen_t size = sizeof failed;

    return errno == EINPROGRESS && ready(true) && getsockopt(m_s, SOL_SOCKET, SO_ERROR, &failed, &size) == 0 &&
           failed == 0;
}

bool Socket::write(const char* from, std::size_t count)
{
    while (count > 0)
    {
        const ssize_t n = ready(true) ? send(m_s, from, count, 0) : -1;

        if (n <= 0)
        {
            return false;
        }

        from += n;
        count -= std::size_t(n);
    }

    return true;
}

} // namespace updraft::macosx
