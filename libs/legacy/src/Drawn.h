// +--------------------------------------------------------------------------------------------------+
// | File:        Drawn.h                                                                             |
// | Description: The glyph of a software category, drawn from rows of characters in one colour.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace updraft::legacy
{

struct Drawn
{
    static constexpr int kGlyph = 12;

    std::string_view category;
    std::uint8_t red;
    std::uint8_t green;
    std::uint8_t blue;
    std::array<std::string_view, kGlyph> rows;
};

} // namespace updraft::legacy
