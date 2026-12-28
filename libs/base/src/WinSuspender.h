// +--------------------------------------------------------------------------------------------------+
// | File:        WinSuspender.h                                                                      |
// | Description: Suspends whole processes with ntdll's NtSuspendProcess (what Process Explorer's     |
// |              Suspend uses; the documented alternative, SuspendThread on every thread, races with |
// |              threads being created) and resumes exactly the ones it suspended.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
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
// Suspends whole processes with ntdll's NtSuspendProcess (what Process Explorer's Suspend uses; the documented
// alternative, SuspendThread on every thread, races with threads being created) and resumes exactly the ones it
// suspended.
class WinSuspender
{
public:
    using NtCall = LONG(NTAPI*)(HANDLE);

    static NtCall call(const char* name)
    {
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");

        return ntdll ? reinterpret_cast<NtCall>(GetProcAddress(ntdll, name)) : nullptr;
    }

    static bool available() { return call("NtSuspendProcess") && call("NtResumeProcess"); }

    bool suspendAll(const std::vector<DWORD>& pids);

    void resumeAll();

private:
    std::vector<HANDLE> m_held;
};

#endif

} // namespace updraft::base
