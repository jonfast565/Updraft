// +--------------------------------------------------------------------------------------------------+
// | File:        PosixChild.h                                                                        |
// | Description: One child process: spawned with its output on a pipe, drained while it runs, reaped |
// |              on every path.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PauseClock.h"
#include "updraft/base/Process.h"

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
// One child process: spawned with its output on a pipe, drained while it runs, reaped on every path.
class PosixChild
{
public:
    // The child's working folder: the standard call where the SDK has it, the older _np one elsewhere (glibc, macOS <
    // 26).
    static int addChdir(posix_spawn_file_actions_t* fa, const std::string& dir)
    {
#if defined(__APPLE__) && defined(__MAC_OS_X_VERSION_MIN_REQUIRED) && __MAC_OS_X_VERSION_MIN_REQUIRED >= 260000
        return posix_spawn_file_actions_addchdir(fa, dir.c_str());
#else
        return posix_spawn_file_actions_addchdir_np(fa, dir.c_str());
#endif
    }

public:
    explicit PosixChild(const Process::Options& o)
        : m_options(o)
    {}

    ~PosixChild();

    Process::Outcome run(const std::string& program, const std::vector<std::string>& args);

private:
    bool spawn(const std::string& program, const std::vector<std::string>& args);

    bool separateStderr() const { return !m_options.mergeStderr && m_options.captureStderr; }

    static bool openPipe(int fds[2], std::string* err);

    // The pipes the options ask for; -1 stays in the ends of one that isn't needed.
    bool openPipes(int fds[2], int errFds[2]);

    // The read end of a pipe that holds Options::input whole and is closed behind it; -1 with an error.
    int inputPipe();

    // Where the child's stdout and stderr go.
    void addOutput(posix_spawn_file_actions_t* fa, int outputFd, int errorFd) const;

    static void closeOpen(int fd); // nothing for -1

public:
    static std::vector<char*> argv(const std::string& program, const std::vector<std::string>& args);

private:
    // Reads until the child closes its ends (or the time is up): waiting first would block once a pipe fills.
    void drain();

    // One read from a pipe that poll says is ready; the end of the pipe closes it.
    void readFrom(int* fd, const std::function<void(std::string_view)>& sink, std::string* into);

    void reap();

    // Killed (a stopped group too: SIGKILL needs no SIGCONT) and reaped, with the reason.
    void end(int* status, bool* flag, const char* why);

    // The pipes stay open, so what the child still prints cannot end it (SIGPIPE).
    void leaveRunning()
    {
        m_readFd = m_errFd = -1;
        m_out.error = "left running";
    }

    // The child, or its whole group. Called only by this thread, and only before the child is reaped.
    void kill(int sig) const { ::kill(m_options.processGroup ? -m_pid : m_pid, sig); }

    // Stops or continues the child when Options::paused changes; the clock stands still while it is stopped.
    void applyPause();

    bool cancelledNow() const { return m_options.cancelled && m_options.cancelled(); }

    bool leftNow() const { return m_options.leave && m_options.leave(); }

    // Whether the child has exited, leaving it to reap() to collect.
    bool childExited() const
    {
        siginfo_t info{};

        return ::waitid(P_PID, id_t(m_pid), &info, WEXITED | WNOHANG | WNOWAIT) == 0 && info.si_pid == m_pid;
    }

    Process::Options m_options;
    Process::Outcome m_out;
    PauseClock m_clock{ m_options.timeoutMs };
    std::size_t m_printed = 0; // on both pipes
    pid_t m_pid = -1;
    int m_readFd = -1;
    int m_errFd = -1;
};

#endif

} // namespace updraft::base
