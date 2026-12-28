// +--------------------------------------------------------------------------------------------------+
// | File:        Broadcaster.h                                                                       |
// | Description: One UDP socket that may broadcast, sending from one of this machine's addresses.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <cstdint>
#include <string>

namespace updraft::agent
{

// One UDP socket that may broadcast, sending from one of this machine's addresses.
class Broadcaster
{
public:
    explicit Broadcaster(const std::string& from)
        : m_fd(::socket(AF_INET, SOCK_DGRAM, 0))
    {
        const int on = 1;
        sockaddr_in address = addressOf(from, 0);

        m_ok = valid() &&
               ::setsockopt(m_fd, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof on) == 0 &&
               ::bind(m_fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0;
    }

    ~Broadcaster();

    Broadcaster(const Broadcaster&) = delete;
    Broadcaster& operator=(const Broadcaster&) = delete;

    bool send(const std::string& packet, const std::string& to, int port) const
    {
        const sockaddr_in address = addressOf(to, port);

        return m_ok && ::sendto(m_fd, packet.data(), int(packet.size()), 0, reinterpret_cast<const sockaddr*>(&address),
                                sizeof address) == long(packet.size());
    }

private:
#ifdef _WIN32
    using Socket = SOCKET;

    bool valid() const { return m_fd != INVALID_SOCKET; }
#else
    using Socket = int;

    bool valid() const { return m_fd >= 0; }
#endif
    static sockaddr_in addressOf(const std::string& dotted, int port)
    {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(std::uint16_t(port));

        inet_pton(AF_INET, dotted.c_str(), &address.sin_addr);
        return address;
    }

    Socket m_fd;
    bool m_ok = false;
};

} // namespace updraft::agent
