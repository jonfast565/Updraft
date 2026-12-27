// +--------------------------------------------------------------------------------------------------+
// | File:        Colour.h                                                                            |
// | Description: A colour of a terminal cell, or the reader's own default.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/terminal_screen/Export.h"

#include <cstdint>

namespace updraft::terminal_screen
{

struct UPDRAFT_TERMINAL_SCREEN_EXPORT Colour
{
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    bool isDefault = true; // the reader's own foreground or background
    bool operator==(const Colour&) const = default;
};

} // namespace updraft::terminal_screen
