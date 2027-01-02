#include "Socket.h"

#include "RiscSystem.h"

#include <cstring>
#include <cerrno>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

namespace updraft::riscos
{

Socket::Socket(int patience, Pause pause)
    : m_socket(socket(AF_INET, SOCK_STREAM, 0)),
      m_patience(patience),
      m_pause(std::move(pause))
{
    int on = 1;
    if (m_socket >= 0)
    {
        ioctl(m_socket, FIONBIO, &on);
    }
}

Socket::~Socket()
{
    if (m_socket >= 0)
    {
        close(m_socket);
    }
}

int Socket::waits(bool toWrite) const
{
    fd_set one;
    timeval none = {};

    FD_ZERO(&one);
    FD_SET(m_socket, &one);

    return select(m_socket + 1, toWrite ? nullptr : &one, toWrite ? &one : nullptr, nullptr, &none);
}

bool Socket::ready(bool toWrite) const
{
    const std::uint32_t start = RiscSystem::ticks();
    while (RiscSystem::ticks() - start < std::uint32_t(m_patience) * 100)
    {
        if (const int found = waits(toWrite); found != 0)
        {
            return found > 0;
        }

        if (!m_pause())
        {
            return false;
        }
    }

    return false;
}

bool Socket::connect(const addrinfo& to)
{
    if (m_socket < 0 || m_socket >= FD_SETSIZE)
    {
        return false;
    }

    if (::connect(m_socket, to.ai_addr, to.ai_addrlen) == 0)
    {
        return true;
    }

    int failed = 0;
    socklen_t size = sizeof failed;

    return errno == EINPROGRESS && ready(true) && getsockopt(m_socket, SOL_SOCKET, SO_ERROR, &failed, &size) == 0 &&
           failed == 0;
}

std::ptrdiff_t Socket::read(char* to, std::size_t max)
{
    return ready(false) ? recv(m_socket, to, max, 0) : -1;
}

bool Socket::write(const char* from, std::size_t count)
{
    while (count > 0)
    {
        const ssize_t n = ready(true) ? send(m_socket, from, count, 0) : -1;

        if (n <= 0)
        {
            return false;
        }

        from += n;
        count -= std::size_t(n);
    }

    return true;
}

} // namespace updraft::riscos
