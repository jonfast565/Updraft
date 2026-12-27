// +--------------------------------------------------------------------------------------------------+
// | File:        WinVersion.h                                                                        |
// | Description: Windows: the version and build of the system, and whether it is a workstation.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/utsname.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif
#include <cstdio>

namespace updraft::base
{

#ifdef _WIN32
struct WinVersion
{
    DWORD major = 0;
    DWORD minor = 0;
    DWORD build = 0;
    bool workstation = true;
};

#endif

} // namespace updraft::base
