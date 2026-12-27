// +--------------------------------------------------------------------------------------------------+
// | File:        NotesPane.h                                                                         |
// | Description: A text to read, with a scroll bar.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScrollBar.h"

#include <string>

#include <TextEdit.h>

namespace updraft::macos9
{

// A text to read, with a scroll bar.
class NotesPane
{
public:
    NotesPane(WindowPtr window, ControlHandle inside, const Rect& frame);

    void show(const std::string& text); // "" = the whole field goes
    void draw(bool active) const;       // where the window is being drawn

    bool owns(ControlHandle control) const { return m_bar.is(control); }

    void click(Point at, short modifiers) { m_bar.click(at, modifiers); }

private:
    void scrolled();
    WindowPtr m_window;
    Rect m_frame;
    Rect m_inside;
    ScrollBar m_bar;
    TEHandle m_text = nullptr;
};

} // namespace updraft::macos9
