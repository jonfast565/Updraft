// +--------------------------------------------------------------------------------------------------+
// | File:        ScrollBar.h                                                                         |
// | Description: A scroll bar that calls `moved` while the mouse is held on it.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Platinum.h"

#include <functional>

namespace updraft::macos9
{

// A scroll bar that calls `moved` while the mouse is held on it.
class ScrollBar
{
public:
    static constexpr int kWidth = 16;
    ScrollBar(WindowPtr window, ControlHandle inside, std::function<void()> moved);
    ScrollBar(const ScrollBar&) = delete;
    ScrollBar& operator=(const ScrollBar&) = delete;

    void place(const Rect& beside); // at its right edge, inside it
    void range(int all, int shown); // back to the start
    bool scrollTo(int to);          // false = it was there already

    int value() const { return GetControlValue(m_bar); }

    void show(bool visible) { platinum::SetControlVisibility(m_bar, visible, false); }

    bool is(ControlHandle control) const { return control == m_bar; }

    void click(Point at, short modifiers);

private:
    static pascal void pressed(ControlHandle bar, short part)
    {
        follow(bar, part);
    } // whole here: the 68K compiler fails otherwise

    static void follow(ControlHandle bar, short part);
    ControlHandle m_bar;
    // how much fits, and what was last shown
    int m_shown = 1;
    int m_drawn = 0;
    std::function<void()> m_moved;
};

} // namespace updraft::macos9
