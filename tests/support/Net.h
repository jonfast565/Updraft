// +--------------------------------------------------------------------------------------------------+
// | File:        Net.h                                                                               |
// | Description: The few socket calls that differ between POSIX and Winsock.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace updraft::test
{

// The few socket calls that differ between POSIX and Winsock.
class Net
{
public:
#ifdef _WIN32
    using Fd = SOCKET;
    static constexpr Fd invalid = INVALID_SOCKET;

    static void startup()
    {
        static const bool once = []
        {
            WSADATA data;

            return WSAStartup(MAKEWORD(2, 2), &data) == 0;
        }();

        (void)once;
    }

    static void close(Fd fd) { closesocket(fd); }

    static void nonBlocking(Fd fd)
    {
        u_long on = 1;

        ioctlsocket(fd, FIONBIO, &on);
    }

    static bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }

    static int poll(Fd fd, short events, int ms)
    {
        WSAPOLLFD p{ fd, events, 0 };

        return WSAPoll(&p, 1, ms) > 0 ? p.revents : 0;
    }

    static long send(Fd fd, const char* p, std::size_t n) { return ::send(fd, p, int(n), 0); }

    static long recv(Fd fd, char* p, std::size_t n) { return ::recv(fd, p, int(n), 0); }
#else
    using Fd = int;
    static constexpr Fd invalid = -1;

    static void startup() {}

    static void close(Fd fd) { ::close(fd); }

    static void nonBlocking(Fd fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK); }

    static bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }

    static int poll(Fd fd, short events, int ms)
    {
        pollfd currentPoll{ fd, events, 0 };

        return ::poll(&currentPoll, 1, ms) > 0 ? currentPoll.revents : 0;
    }

    static long send(Fd fd, const char* p, std::size_t n)
    {
#ifdef MSG_NOSIGNAL
        return ::send(fd, p, n, MSG_NOSIGNAL);
#else
        return ::send(fd, p, n, 0);
#endif
    }

    static long recv(Fd fd, char* p, std::size_t n) { return ::recv(fd, p, n, 0); }
#endif
    // A blocking connect (the suites only reach this machine), then non-blocking from there on.
    static Fd connect(const std::string& host, std::uint16_t port, std::string* error)
    {
        startup();

        addrinfo hints{};
        addrinfo* found = nullptr;
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;

        if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &found) != 0 || !found)
        {
            *error = "Host not found";

            return invalid;
        }

        Fd fd = invalid;

        for (addrinfo* a = found; a && fd == invalid; a = a->ai_next)
        {
            fd = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);

            if (fd != invalid && ::connect(fd, a->ai_addr, socklen_t(a->ai_addrlen)) != 0)
            {
                close(fd);
                fd = invalid;
            }
        }

        freeaddrinfo(found);

        if (fd == invalid)
        {
            *error = "Connection refused";

            return invalid;
        }

#ifdef SO_NOSIGPIPE
        int on = 1;

        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
        nonBlocking(fd);
        return fd;
    }

    // Closes with a reset instead of a FIN, as QAbstractSocket::abort does for a peer that is mid-exchange.
    static void reset(Fd fd)
    {
        linger otherLinger{};
        otherLinger.l_onoff = 1;
        otherLinger.l_linger = 0;

        setsockopt(fd, SOL_SOCKET, SO_LINGER, reinterpret_cast<const char*>(&otherLinger), sizeof otherLinger);
        close(fd);
    }
};

} // namespace updraft::test
