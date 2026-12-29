// +--------------------------------------------------------------------------------------------------+
// | File:        Bar.h                                                                               |
// | Description: The class Bar                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <cstdlib>
#include <cstring>

namespace updraft::win16
{

struct Bar
{
    HWND window;
    HWND done;
    int at;
};

} // namespace updraft::win16

using namespace updraft::win16;
