#include "Socket.h"

#include <cstring>

#ifdef _WIN32
#pragma comment(lib, "ws2_32")
#else
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <unistd.h>
#endif

namespace updraft::http {

void Socket::prepare(int fd)
{
#ifdef _WIN32
    u_long nb = 1;
    ioctlsocket(SOCKET(fd), FIONBIO, &nb);
#else
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    const int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);   // macOS; Linux passes MSG_NOSIGNAL to send()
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

int Socket::listenOn(const std::string &address, std::uint16_t port, std::string *err)
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE | AI_NUMERICHOST | AI_NUMERICSERV;
    addrinfo *found = nullptr;
    if (::getaddrinfo(address.c_str(), std::to_string(port).c_str(), &hints, &found) != 0 || !found) {
        *err = "not a numeric address to listen on: " + address;
        return -1;
    }
    const int fd = int(::socket(found->ai_family, found->ai_socktype, found->ai_protocol));
    const int one = 1;
    if (fd >= 0) ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&one), sizeof one);
    const bool ok = fd >= 0 && ::bind(fd, found->ai_addr, socklen_t(found->ai_addrlen)) == 0 && ::listen(fd, 128) == 0;
    ::freeaddrinfo(found);
    if (ok) {
        prepare(fd);
        return fd;
    }
    *err = "cannot listen on " + address + ':' + std::to_string(port) + ": " + std::strerror(errno);
    if (fd >= 0) close(fd);
    return -1;
}

std::uint16_t Socket::localPort(int fd)
{
    sockaddr_storage a{};
    socklen_t len = sizeof a;
    if (::getsockname(fd, reinterpret_cast<sockaddr *>(&a), &len) != 0) return 0;
    if (a.ss_family == AF_INET) return ntohs(reinterpret_cast<sockaddr_in *>(&a)->sin_port);
    if (a.ss_family == AF_INET6) return ntohs(reinterpret_cast<sockaddr_in6 *>(&a)->sin6_port);
    return 0;
}

int Socket::accept(int listener)
{
    const auto s = ::accept(listener, nullptr, nullptr);
#ifdef _WIN32
    if (s == INVALID_SOCKET) return -1;
#else
    if (s < 0) return -1;
#endif
    prepare(int(s));
    return int(s);
}

long Socket::receive(int fd, char *buf, std::size_t size)
{
    const auto n = ::recv(fd, buf, int(size), 0);
    if (n >= 0) return long(n);
    return wouldBlock() ? -1 : -2;
}

long Socket::send(int fd, const char *data, std::size_t size)
{
#ifdef MSG_NOSIGNAL
    const auto n = ::send(fd, data, size, MSG_NOSIGNAL);
#else
    const auto n = ::send(fd, data, int(size), 0);
#endif
    if (n >= 0) return long(n);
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
