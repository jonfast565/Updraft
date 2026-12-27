#include "PosixPty.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

namespace updraft::terminal
{

PosixPty::~PosixPty()
{
    hangUp();
    ::close(m_master); // before waiting: macOS lets no program exit whose last output is still unread

    for (int i = 0; i < 100 && !reap(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    kill(SIGKILL);

    while (!reap())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

bool PosixPty::read(std::string* out, std::size_t max)
{
    out->resize(max);

    while (!m_hungUp)
    {
        const bool isReady = ready(POLLIN);

        if (!isReady && reap())
        {
            return false; // something it left behind may still hold the terminal open
        }

        if (!isReady)
        {
            continue;
        }

        const ssize_t count = ::read(m_master, out->data(), max);

        if (count > 0)
        {
            out->resize(std::size_t(count));
            return true;
        }

        if (count < 0 && (errno == EINTR || errno == EAGAIN))
        {
            continue;
        }

        return false; // Linux says EIO here, macOS end of file
    }

    return false;
}

bool PosixPty::write(std::string_view data)
{
    while (!data.empty())
    {
        if (m_hungUp)
        {
            return false;
        }

        const bool isReady = ready(POLLOUT);

        if (!isReady && reap())
        {
            return false;
        }

        if (!isReady)
        {
            continue;
        }

        const ssize_t count = ::write(m_master, data.data(), data.size());
        if (count > 0)
        {
            data.remove_prefix(std::size_t(count));
        }
        else if (count < 0 && errno != EINTR && errno != EAGAIN)
        {
            return false;
        }
    }

    return true;
}

void PosixPty::hangUp()
{
    if (m_hungUp.exchange(true))
    {
        return;
    }

    m_foreground = ::tcgetpgrp(m_master);
    kill(SIGHUP);
    kill(SIGCONT);
}

std::optional<int> PosixPty::exitCode()
{
    for (int i = 0; i < 100 && !reap(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    const std::lock_guard lock(m_lock);

    if (!m_reaped || m_hungUp)
    {
        return std::nullopt;
    }

    return WIFEXITED(m_status) ? WEXITSTATUS(m_status) : 128 + WTERMSIG(m_status);
}

bool PosixPty::reap()
{
    const std::lock_guard lock(m_lock);

    if (!m_reaped && ::waitpid(m_pid, &m_status, WNOHANG) == m_pid)
    {
        m_reaped = true;
    }

    return m_reaped;
}

void PosixPty::kill(int signal)
{
    const std::lock_guard lock(m_lock);

    if (!m_reaped)
    {
        ::kill(-m_pid, signal); // not after it was reaped: the number may be another's
    }

    if (m_foreground > 1 && m_foreground != m_pid && m_foreground != ::getpgrp())
    {
        ::kill(-m_foreground, signal);
    }
}

} // namespace updraft::terminal
