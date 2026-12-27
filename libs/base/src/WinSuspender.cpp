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
#include <vector>

namespace updraft::base
{

#ifdef _WIN32
bool WinSuspender::suspendAll(const std::vector<DWORD>& pids)
{
    const NtCall suspend = call("NtSuspendProcess");

    if (!suspend || !call("NtResumeProcess"))
    {
        return false;
    }

    for (const DWORD pid : pids)
    {
        HANDLE handle = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);

        if (!handle)
        {
            continue; // it has just exited
        }

        if (suspend(handle) >= 0)
        {
            m_held.push_back(handle);
        }
        else
        {
            CloseHandle(handle);
        }
    }

    return true;
}

void WinSuspender::resumeAll()
{
    const NtCall resume = call("NtResumeProcess");
    for (HANDLE h : m_held)
    {
        if (resume)
        {
            resume(h);
        }

        CloseHandle(h);
    }

    m_held.clear();
}

#endif

} // namespace updraft::base
