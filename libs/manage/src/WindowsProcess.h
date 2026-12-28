// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsProcess.h                                                                    |
// | Description: Windows: reads a process's times, memory, user and command line, and whether the    |
// |              system depends on it.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <winternl.h>
#include <vector>
#endif
#include <cstdint>
#include <string>

namespace updraft::manage
{

#ifdef _WIN32
class WindowsProcess
{
public:
    static std::uint64_t number(const FILETIME& t) { return (std::uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime; }

    static bool times(HANDLE h, std::uint64_t* started, std::uint64_t* cpuMs);

    static std::uint64_t memory(HANDLE h)
    {
        PROCESS_MEMORY_COUNTERS m{};

        return GetProcessMemoryInfo(h, &m, sizeof m) ? std::uint64_t(m.WorkingSetSize) : 0;
    }

    static std::string user(HANDLE h);

    // Windows 8.1 and later tell it for a handle; before, the program's name has to do.
    static std::string command(HANDLE h);

    // Windows itself stops with one of these.
    static bool critical(HANDLE h)
    {
        BOOL is = FALSE;

        return IsProcessCritical(h, &is) && is;
    }
};

#endif

} // namespace updraft::manage
