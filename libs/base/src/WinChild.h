// +--------------------------------------------------------------------------------------------------+
// | File:        WinChild.h                                                                          |
// | Description: Windows: CreateProcessW with a pipe for the output (written, not yet verified on    |
// |              Windows).                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PauseClock.h"
#include "updraft/base/Process.h"
#include "WinSuspender.h"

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

#ifdef _WIN32
// Windows: CreateProcessW with a pipe for the output (written, not yet verified on Windows).
class WinChild
{
public:
    explicit WinChild(const Process::Options& o)
        : m_options(o)
    {}

    ~WinChild();

    Process::Outcome run(const std::string& program, const std::vector<std::string>& args);

private:
    // What the child gets as its stdin, stdout and stderr; closed here once it runs.
    struct ChildEnds
    {
        HANDLE write = nullptr;
        HANDLE writeErr = nullptr;
        HANDLE nul = nullptr;
        HANDLE nulOut = nullptr;
        HANDLE nulErr = nullptr;
    };

    bool spawn(const std::string& program, const std::vector<std::string>& args);

    bool openPipes(SECURITY_ATTRIBUTES* sa, ChildEnds* ends);

    // The null devices the options ask for.
    void openNulls(SECURITY_ATTRIBUTES* sa, ChildEnds* ends) const;

    static HANDLE openNull(DWORD access, SECURITY_ATTRIBUTES* sa);

    HANDLE outputEnd(const ChildEnds& ends) const;

    HANDLE errorEnd(const ChildEnds& ends) const;

    static void closeEnds(const ChildEnds& ends);

    // A job of its own, so TerminateJobObject ends what the child started; without one (a job that does not allow
    // nesting) only the child itself is stopped. Then the child's first thread runs.
    void joinJob();

    void kill();

    // The processes in the child's job (or the child alone), as their ids.
    std::vector<DWORD> members() const;

    void applyPause();

    bool leftNow() const { return m_options.leave && m_options.leave(); }

    void drain();

    // Whatever a pipe holds now (false: nothing); a pipe whose writer is gone is closed.
    bool readFrom(HANDLE* pipe, const std::function<void(std::string_view)>& sink, std::string* into);

    void finish();

    Process::Options m_options;
    Process::Outcome m_out;
    PauseClock m_clock{ m_options.timeoutMs };
    WinSuspender m_suspended;
    std::size_t m_printed = 0; // on both pipes
    HANDLE m_read = nullptr;
    HANDLE m_readErr = nullptr;
    HANDLE m_job = nullptr;
    PROCESS_INFORMATION m_pi{};
};

#endif

} // namespace updraft::base
