// +--------------------------------------------------------------------------------------------------+
// | File:        Handle.h                                                                            |
// | Description: Windows: a system handle that is closed when it goes out of scope.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#include <windows.h>
#include <wtsapi32.h>
#endif
#if !(defined(_WIN32)) && (defined(__APPLE__))
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace updraft::agent
{

#ifdef _WIN32
struct Handle
{
    HANDLE h = nullptr;

    ~Handle()
    {
        if (h)
        {
            CloseHandle(h);
        }
    }
};

#endif

} // namespace updraft::agent
