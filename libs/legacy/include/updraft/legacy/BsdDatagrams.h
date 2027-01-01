// +--------------------------------------------------------------------------------------------------+
// | File:        BsdDatagrams.h                                                                      |
// | Description: Datagrams on systems with BSD's sockets: old Mac OS X and RISC OS.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Datagrams.h"

#include <cstdint>
#include <cstring> // FD_ZERO is a memset on RISC OS
#include <functional>
#include <netinet/in.h>
#include <string>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>

namespace updraft::legacy
{

// Datagrams on systems with BSD's sockets: old Mac OS X and RISC OS. Only included there.
class BsdDatagrams : public Datagrams
{
public:
    // `pause`: called many times a second while it waits; false: give up. `to`: whom it asks, for tests.
    explicit BsdDatagrams(std::function<bool()> pause, std::uint32_t to = INADDR_BROADCAST)
        : m_socket(::socket(AF_INET, SOCK_DGRAM, 0)),
          m_pause(std::move(pause)),
          m_to(to)
    {
        const int on = 1;
        if (m_socket >= 0)
        {
            ::setsockopt(m_socket, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof on);
        }
    }

    ~BsdDatagrams() override
    {
        if (m_socket >= 0)
        {
            ::close(m_socket);
        }
    }

    BsdDatagrams(const BsdDatagrams&) = delete;
    BsdDatagrams& operator=(const BsdDatagrams&) = delete;

    bool shout(const std::string& text, int port) override
    {
        sockaddr_in to = {};
        to.sin_family = AF_INET;
        to.sin_port = htons(std::uint16_t(port));
        to.sin_addr.s_addr = htonl(m_to);

        return m_socket >= 0 && m_socket < FD_SETSIZE &&
               ::sendto(m_socket, text.data(), text.size(), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to) ==
                   ssize_t(text.size());
    }

    // Counted in pauses, since not all of these systems have a clock that all of this could ask.
    std::string next(int milliseconds) override
    {
        for (int waited = 0; waited <= milliseconds; waited += kStep)
        {
            fd_set one;
            timeval step = { 0, kStep * 1000 };

            FD_ZERO(&one);
            FD_SET(m_socket, &one);

            if (::select(m_socket + 1, &one, nullptr, nullptr, &step) > 0)
            {
                char text[kMost];
                const ssize_t n = ::recv(m_socket, text, sizeof text, 0);

                return n > 0 ? std::string(text, std::size_t(n)) : std::string();
            }

            if (!m_pause())
            {
                return {};
            }
        }

        return {};
    }

private:
    static constexpr int kStep = 50; // milliseconds

    int m_socket;
    std::function<bool()> m_pause;
    std::uint32_t m_to;
};

} // namespace updraft::legacy
