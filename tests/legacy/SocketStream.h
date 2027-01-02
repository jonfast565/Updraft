// +--------------------------------------------------------------------------------------------------+
// | File:        SocketStream.h                                                                      |
// | Description: A connection of the small client on a real socket, which can record what went over  |
// |              it.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A connection of the small client on a real socket, and what went over it.
#include "support/TcpSocket.h"
#include "updraft/stuffit/Stream.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace updraft::test
{

class SocketStream : public legacy::Stream
{
public:
    explicit SocketStream(std::string* tap = nullptr, std::function<bool()> goesOn = {})
        : m_tap(tap),
          m_goesOn(std::move(goesOn))
    {}

    bool open(const std::string& server, int port)
    {
        m_s.connectToHost(server, std::uint16_t(port));
        return m_s.waitForConnected(5000);
    }

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        if (m_have.empty())
        {
            if (!arrives())
            {
                return 0;
            }

            m_have = m_s.readAll();

            if (m_tap)
            {
                *m_tap += m_have;
            }
        }

        const std::size_t n = std::min(max, m_have.size());

        m_have.copy(to, n);
        m_have.erase(0, n);
        return std::ptrdiff_t(n);
    }

    bool write(const char* from, std::size_t count) override
    {
        if (m_tap)
        {
            m_tap->append(from, count);
        }

        m_s.write(std::string(from, count));
        return true;
    }

    Ready ready() override
    {
        return !m_have.empty() || m_s.state() == TcpSocket::UnconnectedState || m_s.waitForReadyRead(0) ? Ready::Yes
                                                                                                        : Ready::No;
    }

    bool finish() override { return true; }

    static std::unique_ptr<legacy::Stream> to(const std::string& server, int port, std::string* why,
                                              std::string* tap = nullptr, std::function<bool()> goesOn = {})
    {
        auto stream = std::make_unique<SocketStream>(tap, std::move(goesOn));
        if (stream->open(server, port))
        {
            return stream;
        }

        *why = "nobody answers";

        return nullptr;
    }

private:
    bool arrives() // as the clients wait: in between they ask whether to go on
    {
        for (int i = 0; m_goesOn && i < 250; ++i)
        {
            if (m_s.waitForReadyRead(20))
            {
                return true;
            }

            if (!m_goesOn())
            {
                return false;
            }
        }

        return !m_goesOn && m_s.waitForReadyRead(5000);
    }

    TcpSocket m_s;
    std::string m_have;
    std::string* m_tap;
    std::function<bool()> m_goesOn;
};

} // namespace updraft::test
