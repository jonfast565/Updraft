// +--------------------------------------------------------------------------------------------------+
// | File:        TcpSocket.h                                                                         |
// | Description: A blocking TCP connection with an interface like QTcpSocket.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Net.h"
#include "Wait.h"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

// A TCP client for the suites, with the parts of QTcpSocket they use. Waiting goes through Wait::pump in small
// slices, so a server running on the suite's own event loop (a Qt transport under a Qt main) keeps serving.

namespace updraft::test
{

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
        const auto ready = [this]
        {
            return Net::poll(m_fd, POLLIN, 0) != 0;
        };

        return pumpUntil(ready, ms);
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
                const auto ready = [this]
                {
                    return Net::poll(m_fd, POLLOUT, 0) != 0;
                };

                pumpUntil(ready, 10000);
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
