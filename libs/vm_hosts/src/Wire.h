// +--------------------------------------------------------------------------------------------------+
// | File:        Wire.h                                                                              |
// | Description: One connection to QEMU's control socket, line by line, with a single time limit for |
// |              the whole exchange.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/QmpClient.h"

#include <chrono>
#ifndef _WIN32
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace updraft::vm_hosts
{

#ifndef _WIN32
class Wire
{
public:
    Wire()
        : m_until(Clock::now() + std::chrono::milliseconds(QmpClient::kTimeoutMs))
    {}

    ~Wire()
    {
        if (m_fd >= 0)
        {
            ::close(m_fd);
        }
    }

    Wire(const Wire&) = delete;
    Wire& operator=(const Wire&) = delete;

    // 0 or errno
    int open(const std::string& path);

    bool send(std::string_view text);

    bool line(std::string* out);

    bool answer(QmpClient::Answer* out);

private:
    using Clock = std::chrono::steady_clock;

    bool ready(short what) const;

    int m_fd = -1;
    std::string m_in;
    Clock::time_point m_until; // for all of it: events that never end don't keep it waiting
};

#endif

} // namespace updraft::vm_hosts
