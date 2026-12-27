// +--------------------------------------------------------------------------------------------------+
// | File:        Modifiers.h                                                                         |
// | Description: Which of Shift, Alt and Ctrl are held with a key sent to a terminal.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/terminal_screen/Export.h"

namespace updraft::terminal_screen
{

struct UPDRAFT_TERMINAL_SCREEN_EXPORT Modifiers
{
    bool shift = false;
    bool alt = false;
    bool ctrl = false;
};

} // namespace updraft::terminal_screen
