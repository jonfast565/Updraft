// +--------------------------------------------------------------------------------------------------+
// | File:        Fd.h                                                                                |
// | Description: A POSIX file descriptor that is closed when it goes out of scope.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <utility>

namespace updraft::terminal
{

struct Fd
{
    int fd = -1;

    ~Fd()
    {
        if (fd >= 0)
        {
            ::close(fd);
        }
    }

    int release() { return std::exchange(fd, -1); }
};

} // namespace updraft::terminal
