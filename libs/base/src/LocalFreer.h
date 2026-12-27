// +--------------------------------------------------------------------------------------------------+
// | File:        LocalFreer.h                                                                        |
// | Description: Windows: memory from the system that is given back with LocalFree when it goes out  |
// |              of scope.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace updraft::base
{

#ifdef _WIN32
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

#endif

} // namespace updraft::base
