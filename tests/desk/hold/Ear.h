// +--------------------------------------------------------------------------------------------------+
// | File:        Ear.h                                                                               |
// | Description: Everybody else: what still arrives at a device.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cerrno>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <fcntl.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

namespace holdtest
{

// Everybody else: what still arrives at a device.
class Ear
{
public:
    explicit Ear(const std::string& node)
        : m_fd(::open(node.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC))
    {}

    ~Ear() { ::close(m_fd); }

    int heard() // events since the last call
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));

        input_event e[64];
        int n = 0;

        for (ssize_t got; (got = ::read(m_fd, e, sizeof e)) > 0;)
        {
            n += int(std::size_t(got) / sizeof e[0]);
        }

        return n;
    }

private:
    int m_fd;
};

} // namespace holdtest
