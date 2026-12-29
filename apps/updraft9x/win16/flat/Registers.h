// +--------------------------------------------------------------------------------------------------+
// | File:        Registers.h                                                                         |
// | Description: The class Registers                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../boot.h"

#include <cstdint>

namespace updraft::win16
{

struct Registers
{
    std::uint16_t ax;
    std::uint16_t bx;
    std::uint16_t cx;
    std::uint16_t dx;
    std::uint16_t si;
    std::uint16_t di;
    std::uint16_t ds;
    std::uint16_t es;
    std::uint16_t flags;
};

} // namespace updraft::win16
