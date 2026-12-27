// +--------------------------------------------------------------------------------------------------+
// | File:        Process.h                                                                           |
// | Description: Windows: a handle to another process, opened by its id and closed when it goes out  |
// |              of scope.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <psapi.h>
#include <tlhelp32.h>

namespace updraft::win9x
{

class Process
{
public:
    explicit Process(DWORD id); // the last is Vista's, for programs with more rights

    ~Process()
    {
        if (m_h)
        {
            CloseHandle(m_h);
        }
    }

    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    operator HANDLE() const { return m_h; }

private:
    HANDLE m_h = nullptr;
};

} // namespace updraft::win9x
