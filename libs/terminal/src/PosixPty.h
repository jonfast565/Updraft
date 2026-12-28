// +--------------------------------------------------------------------------------------------------+
// | File:        PosixPty.h                                                                          |
// | Description: A shell on a pseudo-terminal of macOS or Linux.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/terminal/Pty.h"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

namespace updraft::terminal
{

class PosixPty final : public Pty
{
public:
    PosixPty(int master, pid_t pid)
        : m_master(master),
          m_pid(pid)
    {}

    ~PosixPty() override;

    bool read(std::string* out, std::size_t max) override;

    bool write(std::string_view data) override;

    void resize(int cols, int rows) override
    {
        winsize size = sizeOf(cols, rows);

        ::ioctl(m_master, TIOCSWINSZ, &size);
    }

    // What runs in the foreground hears it too, as when a terminal window is closed.
    void hangUp() override;

    std::optional<int> exitCode() override;

    static winsize sizeOf(int cols, int rows)
    {
        winsize otherWinsize{};
        otherWinsize.ws_col = static_cast<unsigned short>(cols);
        otherWinsize.ws_row = static_cast<unsigned short>(rows);

        return otherWinsize;
    }

private:
    bool ready(short what) const
    {
        pollfd otherPoll{ m_master, what, 0 };

        return ::poll(&otherPoll, 1, 100) > 0;
    }

    bool reap();

    void kill(int signal);

    const int m_master;
    const pid_t m_pid;
    pid_t m_foreground = 0;
    std::atomic<bool> m_hungUp{ false };
    std::mutex m_lock;
    bool m_reaped = false;
    int m_status = 0;
};

} // namespace updraft::terminal
