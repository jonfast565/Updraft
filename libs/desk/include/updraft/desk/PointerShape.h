// +--------------------------------------------------------------------------------------------------+
// | File:        PointerShape.h                                                                      |
// | Description: A mouse pointer's picture, where the system hands it over apart from the screen.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <vector>

namespace updraft::desk
{

// A mouse pointer's picture, where the system hands it over apart from the screen.
struct PointerShape
{
    int width = 0;
    int height = 0;
    std::vector<std::uint32_t> argb;  // premultiplied
    std::vector<std::uint8_t> invert; // 1 = invert what is behind this pixel (Windows' text cursor); empty = none
};

} // namespace updraft::desk
