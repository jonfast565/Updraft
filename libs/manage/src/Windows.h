// +--------------------------------------------------------------------------------------------------+
// | File:        Windows.h                                                                           |
// | Description: Windows: the windows found that belong to one process.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <winternl.h>
#include <vector>

namespace updraft::manage
{

struct Windows
{
    DWORD pid;
    std::vector<HWND> found;
};

} // namespace updraft::manage
