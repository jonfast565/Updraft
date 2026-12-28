// +--------------------------------------------------------------------------------------------------+
// | File:        MoveFinderRow.h                                                                     |
// | Description: One row of pixels as the search for moved areas reads it: colour only, never zero.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Image.h"

#include <cstddef>
#include <cstring>

namespace updraft::desk
{

struct MoveFinderRow
{
    const std::uint8_t* at;

    std::uint64_t operator[](int x) const
    {
        std::uint32_t c;

        std::memcpy(&c, at + std::ptrdiff_t(x) * 4, 4);
        return (c & 0xFFFFFF) + 1;
    }

    static MoveFinderRow of(const Image& i, int y) { return { i.pixels() + std::ptrdiff_t(y) * i.stride() }; }
};

} // namespace updraft::desk
