#include "Socket.h"

#include "system/SocketCalls.h"

#include <algorithm>
#include <cstring>

namespace updraft::http
{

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
    if (fd >= 0)
    {
        ::setsockopt(fd, SOL_SOCKET, SocketCalls::here().listenOption(), reinterpret_cast<const char*>(&one),
                     sizeof one);
    }

    const bool ok = fd >= 0 && SocketCalls::here().bindTo(fd, *found) && ::listen(fd, 128) == 0;
    const std::string why = ok ? std::string() : SocketCalls::here().lastError(); // before anything else sets another

    ::freeaddrinfo(found);

    if (ok)
    {
        SocketCalls::here().prepare(fd);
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
    const int accepted =
        int(::accept(listener, reinterpret_cast<sockaddr*>(&from), &size)); // Windows: INVALID_SOCKET is -1

    if (accepted < 0)
    {
        return -1;
    }

    SocketCalls::here().prepare(accepted);

    if (peer)
    {
        *peer = peerOf(from);
    }

    return accepted;
}

long Socket::receive(int fd, char* buf, std::size_t size)
{
    const auto result = ::recv(fd, buf, int(size), 0);
    if (result >= 0)
    {
        return long(result);
    }

    return SocketCalls::here().wouldBlock() ? -1 : -2;
}

long Socket::send(int fd, const char* data, std::size_t size)
{
    const auto n = ::send(fd, data, int(std::min(size, kMostAtOnce)), SocketCalls::here().sendFlags());
    if (n >= 0)
    {
        return long(n);
    }

    return SocketCalls::here().wouldBlock() ? -1 : -2;
}

void Socket::shutdownWrite(int fd)
{
    SocketCalls::here().shutdownWrite(fd);
}

void Socket::close(int fd)
{
    SocketCalls::here().close(fd);
}

} // namespace updraft::http
