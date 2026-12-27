// +--------------------------------------------------------------------------------------------------+
// | File:        LocalFreer.h                                                                        |
// | Description: Windows: calls LocalFree on memory the system allocated, when it goes out of scope. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <accctrl.h>
#include <cstdio>

namespace updraft::win9x
{

struct LocalFreer
{
    void* p = nullptr;

    ~LocalFreer()
    {
        if (p)
        {
            LocalFree(p);
        }
    }
};

} // namespace updraft::win9x
