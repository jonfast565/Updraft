// +--------------------------------------------------------------------------------------------------+
// | File:        Rect16.h                                                                            |
// | Description: The class Rect16                                                                    |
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

struct Rect16
{
    std::int16_t left;
    std::int16_t top;
    std::int16_t right;
    std::int16_t bottom;
};

} // namespace updraft::win16

using namespace updraft::win16;
