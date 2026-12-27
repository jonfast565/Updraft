// +--------------------------------------------------------------------------------------------------+
// | File:        LinePane.h                                                                          |
// | Description: One line to type in, with the system's TextEdit.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertButtons.h"
#include "ButtonLook.h"
#include "FontStyle.h"
#include "Platinum.h"
#include "TabInfo.h"

#include <string>

#include <TextEdit.h>

namespace updraft::macos9
{

// One line to type in, with the system's TextEdit. A password shows as dots, and is only typed or deleted at its end.
class LinePane
{
public:
    LinePane(WindowPtr window, const Rect& frame);

    ~LinePane() { TEDispose(m_text); }

    LinePane(const LinePane&) = delete;
    LinePane& operator=(const LinePane&) = delete;

    void show(bool visible, bool secret);
    void set(const std::string& text); // when it is another

    std::string text() const { return m_secret ? m_typed : shown(); }

    void focus(bool on); // has the keyboard

    bool focused() const { return m_focus; }

    bool holds(Point at) const { return m_visible && PtInRect(at, &m_frame); }

    void click(Point at, bool extend);
    void key(char c);
    void command(char c); // x, c, v and a, with the command key
    void idle() const;    // the insertion point blinks
    void draw(bool active) const;

private:
    class Paper; // white below the text, whatever the window has
    static constexpr std::size_t kMost = 1000;
    std::string shown() const;
    void put(const std::string& s) const;
    WindowPtr m_window;
    Rect m_frame;
    TEHandle m_text;
    std::string m_typed; // behind the dots
    bool m_visible = false;
    bool m_secret = false;
    bool m_focus = false;
};

} // namespace updraft::macos9
