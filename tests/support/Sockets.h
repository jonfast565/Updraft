#pragma once
// A TCP client for the suites, with the parts of QTcpSocket they use. Waiting goes through Wait::pump in small
// slices, so a server running on the suite's own event loop (a Qt transport under a Qt main) keeps serving.
#include "Test.h"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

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
            WSADATA d;
            return WSAStartup(MAKEWORD(2, 2), &d) == 0;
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
        pollfd p{ fd, events, 0 };
        return ::poll(&p, 1, ms) > 0 ? p.revents : 0;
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
        addrinfo hints{}, *found = nullptr;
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
        linger l{};
        l.l_onoff = 1;
        l.l_linger = 0;
        setsockopt(fd, SOL_SOCKET, SO_LINGER, reinterpret_cast<const char*>(&l), sizeof l);
        close(fd);
    }
};

class TcpSocket
{
public:
    enum SocketState
    {
        UnconnectedState,
        ConnectedState
    };

    TcpSocket() = default;
    TcpSocket(const TcpSocket&) = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;

    virtual ~TcpSocket() { disconnectFromHost(); }

    void connectToHost(const std::string& host, std::uint16_t port)
    {
        disconnectFromHost();
        m_fd = Net::connect(host, port, &m_error);
    }

    bool waitForConnected(int = 30000) const { return m_fd != Net::invalid; }

    SocketState state() const { return m_fd != Net::invalid ? ConnectedState : UnconnectedState; }

    std::string errorString() const { return m_error.empty() ? std::string("Unknown error") : m_error; }

    // All of it, waiting through the loop while the peer is slow to take it.
    virtual std::int64_t write(std::string_view data)
    {
        if (!sendAll(data))
        {
            return -1;
        }

        return std::int64_t(data.size());
    }

    bool flush() { return state() == ConnectedState; }

    // What has arrived so far, without waiting; the peer closing makes the socket unconnected.
    virtual std::string readAll()
    {
        std::string out;

        char buf[65536];
        while (m_fd != Net::invalid)
        {
            const long n = Net::recv(m_fd, buf, sizeof buf);

            if (n > 0)
            {
                out.append(buf, std::size_t(n));
                continue;
            }

            if (n < 0 && Net::wouldBlock())
            {
                break;
            }

            closeFd(); // EOF or a reset
        }

        return out;
    }

    // Until something can be read (or the peer closed), pumping the loop meanwhile.
    virtual bool waitForReadyRead(int ms = 30000)
    {
        return pumpUntil(
            [this]
            {
                return Net::poll(m_fd, POLLIN, 0) != 0;
            },
            ms);
    }

    void abort()
    {
        if (m_fd == Net::invalid)
        {
            return;
        }

        Net::reset(m_fd);
        m_fd = Net::invalid;
    }

    void disconnectFromHost() { closeFd(); }

protected:
    template <typename Ready>
    bool pumpUntil(Ready ready, int ms)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        for (;;)
        {
            if (m_fd == Net::invalid)
            {
                return false;
            }

            if (ready())
            {
                return true;
            }

            if (std::chrono::steady_clock::now() >= end)
            {
                return false;
            }

            Wait::pump(std::chrono::milliseconds(2));
        }
    }

    bool sendAll(std::string_view data)
    {
        while (!data.empty() && m_fd != Net::invalid)
        {
            const long n = Net::send(m_fd, data.data(), data.size());

            if (n > 0)
            {
                data.remove_prefix(std::size_t(n));
                continue;
            }

            if (n < 0 && Net::wouldBlock())
            {
                pumpUntil(
                    [this]
                    {
                        return Net::poll(m_fd, POLLOUT, 0) != 0;
                    },
                    10000);
                continue;
            }

            closeFd();
        }

        return data.empty();
    }

    void closeFd()
    {
        if (m_fd == Net::invalid)
        {
            return;
        }

        Net::close(m_fd);
        m_fd = Net::invalid;
    }

    Net::Fd m_fd = Net::invalid;
    std::string m_error;
};

} // namespace updraft::test
