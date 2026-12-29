// +--------------------------------------------------------------------------------------------------+
// | File:        Set16.h                                                                             |
// | Description: The class Set16                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstring>
#include <winsock.h>
#include <windows.h>
#include <commdlg.h>
#include <cstdint>

struct Set16
{
    std::uint16_t count;
    std::uint16_t all[FD_SETSIZE];
};
