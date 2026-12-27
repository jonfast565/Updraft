// +--------------------------------------------------------------------------------------------------+
// | File:        Controls.h                                                                          |
// | Description: Makes the window's controls and says what they show.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Platinum.h"

#include <string>
#include <vector>

#include <Menus.h>

namespace updraft::macos9
{

// Makes the window's controls and says what they show.
class Controls
{
public:
    struct Kind
    {
        short kind;
        short value = 0;
        short most = 1;
        bool small = false;
    }; // small: the small system font

    static ControlHandle add(WindowPtr window, Kind kind, const Rect& place, const char* title, ControlHandle inside);
    static void text(ControlHandle control, const std::string& s);
    static void title(ControlHandle control, const std::string& s);
    static void ring(ControlHandle button, bool there); // around the one that Return presses

    static void enable(ControlHandle control, bool can)
    {
        can ? platinum::ActivateControl(control) : platinum::DeactivateControl(control);
    }

    static void list(MenuHandle menu, const std::vector<std::string>& names,
                     int chosen);            // with a mark at the chosen one, -1 = none
    static void press(ControlHandle button); // as a key does: it is seen
};

} // namespace updraft::macos9
