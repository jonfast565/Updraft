// +--------------------------------------------------------------------------------------------------+
// | File:        Windows.h                                                                           |
// | Description: Windows: the windows found that belong to one process.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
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

namespace updraft::manage
{

#ifdef _WIN32
struct Windows
{
    DWORD pid;
    std::vector<HWND> found;
};

#endif

} // namespace updraft::manage
