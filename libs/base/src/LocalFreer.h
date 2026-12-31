// +--------------------------------------------------------------------------------------------------+
// | File:        LocalFreer.h                                                                        |
// | Description: Windows: memory from the system that is given back with LocalFree when it goes out  |
// |              of scope.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>

namespace updraft::base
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

} // namespace updraft::base
