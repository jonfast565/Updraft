// +--------------------------------------------------------------------------------------------------+
// | File:        Point16.h                                                                           |
// | Description: The class Point16                                                                   |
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

struct Point16
{
    std::int16_t x;
    std::int16_t y;
};

} // namespace updraft::win16

using namespace updraft::win16;
