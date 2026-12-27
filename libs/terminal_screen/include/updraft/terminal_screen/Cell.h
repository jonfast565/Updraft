// +--------------------------------------------------------------------------------------------------+
// | File:        Cell.h                                                                              |
// | Description: One character position of a terminal screen: its text, width, attributes and        |
// |              colours.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/terminal_screen/Colour.h"
#include "updraft/terminal_screen/Export.h"

#include <string>

namespace updraft::terminal_screen
{

struct UPDRAFT_TERMINAL_SCREEN_EXPORT Cell
{
    std::u32string text; // a character with its marks; "" = blank, or the second half of a wide one
    int width = 1;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strike = false;
    bool reverse = false;
    bool hidden = false;
    Colour foreground;
    Colour background;
};

} // namespace updraft::terminal_screen
