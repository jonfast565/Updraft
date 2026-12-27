// +--------------------------------------------------------------------------------------------------+
// | File:        Listener.h                                                                          |
// | Description: Listens on a free UDP port of this machine.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/WakeSender.h"

#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::agent;

// Listens on a free UDP port of this machine.
class Listener
{
public:
    Listener();

    ~Listener()
    {
#ifdef _WIN32
        ::closesocket(m_fd);
#else
        ::close(m_fd);
#endif
    }

    WakeSender::Destinations here() const
    {
        return [port = m_port]
        {
            return std::vector<WakeSender::Destination>{ { "127.0.0.1", "127.0.0.1", port } };
        };
    }

    const std::vector<std::string>& packets();

private:
#ifdef _WIN32
    SOCKET m_fd;
#else
    int m_fd;
#endif
    int m_port = 0;
    std::vector<std::string> m_packets;
};
