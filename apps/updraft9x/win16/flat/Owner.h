// +--------------------------------------------------------------------------------------------------+
// | File:        Owner.h                                                                             |
// | Description: The class Owner                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <cstring>
#include <ddeml.h>
#include <cstdint>

namespace updraft::win16
{

struct Owner
{
    std::uint32_t window;
    WNDPROC window32;
    DLGPROC dialog;
};

} // namespace updraft::win16

using namespace updraft::win16;
