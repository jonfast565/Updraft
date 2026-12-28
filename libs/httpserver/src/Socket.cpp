#include "Socket.h"

#include <cstring>
#include <system_error>

#ifdef _WIN32
#pragma comment(lib, "ws2_32")
#else
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <unistd.h>
#endif

namespace updraft::http
{

void Socket::prepare(int fd)
{
#ifdef _WIN32
    u_long nb = 1;

    ioctlsocket(SOCKET(fd), FIONBIO, &nb);

    // a program started from here would otherwise get the socket too, and keep the port busy after this one stops
    SetHandleInformation(HANDLE(SOCKET(fd)), HANDLE_FLAG_INHERIT, 0);
#else
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);

#ifdef SO_NOSIGPIPE
    const int one = 1;

    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one); // macOS; Linux passes MSG_NOSIGNAL to send()
#endif
#endif
}

bool Socket::wouldBlock()
{
#ifdef _WIN32
    return WSAGetLastError() == WSAEWOULDBLOCK;
#else
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
}

std::string Socket::lastError()
{
#ifdef _WIN32
    return std::system_category().message(WSAGetLastError());
#else
    return std::strerror(errno);
#endif
}

// Windows refuses an exclusive port while a connection of the program that had it before is still closing, as after a
// restart of the server; that is over in seconds.
bool Socket::bindTo(int fd, const addrinfo& where)
{
#ifdef _WIN32
    for (int tries = 0; tries < 20; ++tries)
    {
        if (::bind(fd, where.ai_addr, socklen_t(where.ai_addrlen)) == 0)
        {
            return true;
        }

        if (WSAGetLastError() != WSAEADDRINUSE)
        {
            return false;
        }

        Sleep(250);
    }

    return false;
#else
    return ::bind(fd, where.ai_addr, socklen_t(where.ai_addrlen)) == 0;
#endif
}

int Socket::listenOn(const std::string& address, std::uint16_t port, std::string* err)
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE | AI_NUMERICHOST | AI_NUMERICSERV;
    addrinfo* found = nullptr;

    if (::getaddrinfo(address.c_str(), std::to_string(port).c_str(), &hints, &found) != 0 || !found)
    {
        *err = "not a numeric address to listen on: " + address;

        return -1;
    }

    const int fd = int(::socket(found->ai_family, found->ai_socktype, found->ai_protocol));
    const int one = 1;

#ifdef _WIN32
    // There SO_REUSEADDR lets another program bind the very same port and take its connections.
    constexpr int option = SO_EXCLUSIVEADDRUSE;
#else
    constexpr int option = SO_REUSEADDR; // only skips the wait after a restart
#endif

    if (fd >= 0)
    {
        ::setsockopt(fd, SOL_SOCKET, option, reinterpret_cast<const char*>(&one), sizeof one);
    }

    const bool ok = fd >= 0 && bindTo(fd, *found) && ::listen(fd, 128) == 0;
    const std::string why = ok ? std::string() : lastError(); // before anything else sets another

    ::freeaddrinfo(found);

    if (ok)
    {
        prepare(fd);
        return fd;
    }

    *err = "cannot listen on " + address + ':' + std::to_string(port) + ": " + why;

    if (fd >= 0)
    {
        close(fd);
    }

    return -1;
}

std::uint16_t Socket::localPort(int fd)
{
    sockaddr_storage a{};

    socklen_t len = sizeof a;
    if (::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len) != 0)
    {
        return 0;
    }

    if (a.ss_family == AF_INET)
    {
        return ntohs(reinterpret_cast<sockaddr_in*>(&a)->sin_port);
    }

    if (a.ss_family == AF_INET6)
    {
        return ntohs(reinterpret_cast<sockaddr_in6*>(&a)->sin6_port);
    }

    return 0;
}

bool Socket::isV6(int fd)
{
    sockaddr_storage a{};
    socklen_t len = sizeof a;

    return ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len) == 0 && a.ss_family == AF_INET6;
}

Peer Socket::peerOf(int fd)
{
    sockaddr_storage a{};
    socklen_t len = sizeof a;

    return ::getpeername(fd, reinterpret_cast<sockaddr*>(&a), &len) == 0 ? peerOf(a) : Peer{};
}

Peer Socket::peerOf(const sockaddr_storage& a)
{
    unsigned char four[4];
    unsigned char sixteen[16];

    if (a.ss_family == AF_INET)
    {
        std::memcpy(four, &reinterpret_cast<const sockaddr_in*>(&a)->sin_addr, sizeof four);
        return Peer::v4(four);
    }

    if (a.ss_family != AF_INET6)
    {
        return {};
    }

    std::memcpy(sixteen, &reinterpret_cast<const sockaddr_in6*>(&a)->sin6_addr, sizeof sixteen);
    return Peer::v6(sixteen);
}

int Socket::accept(int listener, Peer* peer)
{
    sockaddr_storage from{};
    socklen_t size = sizeof from;
    const auto accepted = ::accept(listener, reinterpret_cast<sockaddr*>(&from), &size);

#ifdef _WIN32
    if (accepted == INVALID_SOCKET)
    {
        return -1;
    }
#else
    if (accepted < 0)
    {
        return -1;
    }
#endif

    prepare(int(accepted));

    if (peer)
    {
        *peer = peerOf(from);
    }

    return int(accepted);
}

long Socket::receive(int fd, char* buf, std::size_t size)
{
    const auto result = ::recv(fd, buf, int(size), 0);
    if (result >= 0)
    {
        return long(result);
    }

    return wouldBlock() ? -1 : -2;
}

long Socket::send(int fd, const char* data, std::size_t size)
{
#ifdef MSG_NOSIGNAL
    const auto n = ::send(fd, data, size, MSG_NOSIGNAL);
#else
    const auto n = ::send(fd, data, int(size), 0);
#endif

    if (n >= 0)
    {
        return long(n);
    }

    return wouldBlock() ? -1 : -2;
}

void Socket::shutdownWrite(int fd)
{
#ifdef _WIN32
    ::shutdown(SOCKET(fd), SD_SEND);
#else
    ::shutdown(fd, SHUT_WR);
#endif
}

void Socket::close(int fd)
{
#ifdef _WIN32
    ::closesocket(SOCKET(fd));
#else
    ::close(fd);
#endif
}

} // namespace updraft::http
