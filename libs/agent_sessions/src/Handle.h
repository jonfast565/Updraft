// +--------------------------------------------------------------------------------------------------+
// | File:        Handle.h                                                                            |
// | Description: Windows: a system handle that is closed when it goes out of scope.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <wtsapi32.h>

namespace updraft::agent
{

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

} // namespace updraft::agent
