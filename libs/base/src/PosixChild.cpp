#include "PosixChild.h"

#include "EnvBlock.h"
#include "PauseClock.h"
#include "updraft/base/Process.h"

#include <algorithm>
#include <cstdlib>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <cerrno>
#include <csignal>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#if !(defined(__APPLE__)) && (defined(__HAIKU__))
#include <FindDirectory.h>
#include <image.h>
#endif
#endif

namespace updraft::base
{

#ifndef _WIN32
PosixChild::~PosixChild()
{
    if (m_readFd >= 0)
    {
        ::close(m_readFd);
    }

    if (m_errFd >= 0)
    {
        ::close(m_errFd);
    }
}

Process::Outcome PosixChild::run(const std::string& program, const std::vector<std::string>& args)
{
    if (!spawn(program, args))
    {
        return std::move(m_out);
    }

    m_out.started = true;
    m_clock = PauseClock(m_options.timeoutMs);
    drain();
    reap();
    return std::move(m_out);
}

bool PosixChild::spawn(const std::string& program, const std::vector<std::string>& args)
{
    int fds[2] = { -1, -1 };
    int errFds[2] = { -1, -1 };

    if (!openPipes(fds, errFds))
    {
        return false;
    }

    m_readFd = fds[0];
    m_errFd = errFds[0];

    const int input = m_options.input.empty() ? -1 : inputPipe();

    if (input < 0 && !m_options.input.empty())
    {
        closeOpen(fds[1]);
        closeOpen(errFds[1]);
        return false;
    }

    posix_spawn_file_actions_t fa;

    posix_spawn_file_actions_init(&fa);

    if (input >= 0)
    {
        posix_spawn_file_actions_adddup2(&fa, input, 0);
    }
    else
    {
        posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    }

    addOutput(&fa, fds[1], errFds[1]);

    if (!m_options.workingDir.empty())
    {
        addChdir(&fa, m_options.workingDir);
    }

    std::vector<char*> argv = PosixChild::argv(program, args);
    EnvBlock env(m_options.environment ? &*m_options.environment : nullptr);
    posix_spawnattr_t attr;

    posix_spawnattr_init(&attr);

    if (m_options.processGroup)
    {
        // a group of its own, led by the child: cancel and pause reach what it starts
        posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
        posix_spawnattr_setpgroup(&attr, 0);
    }

    const int rc = ::posix_spawnp(&m_pid, program.c_str(), &fa, &attr, argv.data(), env.posix());

    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&fa);
    closeOpen(input);
    closeOpen(fds[1]);
    closeOpen(errFds[1]);

    if (rc != 0)
    {
        m_out.error = "cannot start " + program + ": " + std::strerror(rc);
        return false;
    }

    if (m_options.onStarted)
    {
        m_options.onStarted(std::int64_t(m_pid));
    }

    return true;
}

bool PosixChild::openPipes(int fds[2], int errFds[2])
{
    const bool capturing = !m_options.discardOutput && !m_options.forwardOutput;

    if (capturing && !PosixChild::openPipe(fds, &m_out.error))
    {
        return false;
    }

    if (capturing && separateStderr() && !PosixChild::openPipe(errFds, &m_out.error))
    {
        ::close(fds[0]);
        ::close(fds[1]);
        return false;
    }

    return true;
}

void PosixChild::addOutput(posix_spawn_file_actions_t* fa, int outputFd, int errorFd) const
{
    if (m_options.forwardOutput)
    {
        return; // stdout and stderr stay the parent's
    }

    if (m_options.discardOutput)
    {
        posix_spawn_file_actions_addopen(fa, 1, "/dev/null", O_WRONLY, 0);
        posix_spawn_file_actions_adddup2(fa, 1, 2);
        return;
    }

    posix_spawn_file_actions_adddup2(fa, outputFd, 1);

    if (m_options.mergeStderr)
    {
        posix_spawn_file_actions_adddup2(fa, outputFd, 2);
    }
    else if (errorFd >= 0)
    {
        posix_spawn_file_actions_adddup2(fa, errorFd, 2);
    }
    else if (m_options.discardStderr)
    {
        posix_spawn_file_actions_addopen(fa, 2, "/dev/null", O_WRONLY, 0);
    }
}

int PosixChild::inputPipe()
{
    int fds[2] = { -1, -1 };

    if (m_options.input.size() > Process::kMaxInput)
    {
        m_out.error = "the input is too long";
        return -1;
    }

    if (!openPipe(fds, &m_out.error))
    {
        return -1;
    }

    const ssize_t written = ::write(fds[1], m_options.input.data(), m_options.input.size());

    ::close(fds[1]);

    if (written != ssize_t(m_options.input.size()))
    {
        ::close(fds[0]);
        m_out.error = "the input could not be written";
        return -1;
    }

    return fds[0];
}

void PosixChild::closeOpen(int fd)
{
    if (fd >= 0)
    {
        ::close(fd);
    }
}

bool PosixChild::openPipe(int fds[2], std::string* err)
{
    if (::pipe(fds) != 0)
    {
        *err = std::string("pipe: ") + std::strerror(errno);

        return false;
    }

    ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    return true;
}

std::vector<char*> PosixChild::argv(const std::string& program, const std::vector<std::string>& args)
{
    std::vector<char*> list;

    list.push_back(const_cast<char*>(program.c_str()));

    for (const std::string& a : args)
    {
        list.push_back(const_cast<char*>(a.c_str()));
    }

    list.push_back(nullptr);
    return list;
}

void PosixChild::drain()
{
    bool exited = false;
    while ((m_readFd >= 0 || m_errFd >= 0) && !m_clock.expired() && !cancelledNow() && !leftNow() &&
           !m_out.outputTooLarge)
    {
        applyPause();

        pollfd p[2] =
        {
            {
                m_readFd,
                POLLIN,
                0
            },
            {
                m_errFd,
                POLLIN,
                0
            }
        }; // a negative fd is skipped

        // with a cancel or pause check or stopAtExit, wake up often enough to see it even when the child prints
        // nothing
        const bool often = m_options.cancelled || m_options.paused || m_options.leave || m_options.stopAtExit;
        const int wait = exited ? 0 : often ? std::min(100, m_clock.waitMs()) : m_clock.waitMs();
        const int answer = ::poll(p, 2, std::max(exited ? 0 : 1, wait));

        if (answer <= 0 && exited)
        {
            return; // what the program printed before it exited has been read
        }

        if (answer <= 0)
        {
            exited = m_options.stopAtExit && childExited();
            continue;
        }

        if (p[0].revents)
        {
            readFrom(&m_readFd, m_options.onOutput, &m_out.output);
        }

        if (p[1].revents)
        {
            readFrom(&m_errFd, m_options.onErrorOutput, &m_out.errorOutput);
        }
    }
}

void PosixChild::readFrom(int* fd, const std::function<void(std::string_view)>& sink, std::string* into)
{
    char buf[65536];
    const ssize_t n = ::read(*fd, buf, sizeof buf);

    if (n < 0 && errno == EINTR)
    {
        return;
    }

    if (n <= 0)
    {
        ::close(*fd);

        *fd = -1;

        return;
    }

    m_printed += std::size_t(n);

    if (sink)
    {
        sink(std::string_view(buf, std::size_t(n)));
    }
    else
    {
        into->append(buf, std::size_t(n));
    }

    if (m_options.maxOutput && m_printed > m_options.maxOutput)
    {
        kill(SIGKILL);
        m_out.outputTooLarge = true;
        m_out.error = "printed more than " + std::to_string(m_options.maxOutput) + " bytes";
    }
}

void PosixChild::reap()
{
    int status = 0;

    for (;;)
    {
        const pid_t result = ::waitpid(m_pid, &status, WNOHANG);

        if (result == m_pid)
        {
            break;
        }

        if (result < 0 && errno != EINTR)
        {
            m_out.error = std::string("waitpid: ") + std::strerror(errno);
            return;
        }

        if (leftNow())
        {
            return leaveRunning();
        }

        if (cancelledNow())
        {
            return end(&status, &m_out.cancelled, "cancelled");
        }

        if (m_clock.expired())
        {
            return end(&status, &m_out.timedOut, "did not finish in time");
        }

        applyPause();
        ::usleep(10000);
    }

    if (WIFEXITED(status))
    {
        m_out.exitCode = WEXITSTATUS(status);
    }
    else if (!m_out.outputTooLarge)
    {
        m_out.crashed = true;
    }
}

void PosixChild::end(int* status, bool* flag, const char* why)
{
    kill(SIGKILL);

    while (::waitpid(m_pid, status, 0) < 0 && errno == EINTR)
    {
    }

    *flag = true;

    m_out.error = why;
}

void PosixChild::applyPause()
{
    const bool want = m_options.paused && m_options.paused();

    if (want == m_clock.stopped())
    {
        return;
    }

    kill(want ? SIGSTOP : SIGCONT);
    want ? m_clock.stop() : m_clock.go();

    if (m_options.onPauseChanged)
    {
        m_options.onPauseChanged(want);
    }
}

#endif

} // namespace updraft::base
