// +--------------------------------------------------------------------------------------------------+
// | File:        Base.h                                                                              |
// | Description: The multiplier of the rolling hash that looks for moved parts of a screen, and its  |
// |              powers.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <cstring>

namespace updraft::desk
{

struct Base
{
    static constexpr std::uint64_t kBase = 0x9E3779B97F4A7C15ull;

    static constexpr std::uint64_t power(int n) { return n == 0 ? 1 : kBase * power(n - 1); }
};

} // namespace updraft::desk
