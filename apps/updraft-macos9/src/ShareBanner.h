// +--------------------------------------------------------------------------------------------------+
// | File:        ShareBanner.h                                                                       |
// | Description: Who sees this screen, the six digits, and the button that ends it: a window of its  |
// |              own.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Screen.h"

#include <Events.h>
#include <Quickdraw.h>
#include <Windows.h>

namespace updraft::macos9
{

// Who sees this screen, the six digits, and the button that ends it: a window of its own. A program in front of Updraft
// would cover it, so where it is covered the same is drawn over whatever is there.
class ShareBanner
{
public:
    ~ShareBanner() { hide(); }

    void show(const legacy::Screen::Banner& banner);
    void hide();

    bool there() const { return m_window != nullptr; }

    bool takes(const EventRecord& event); // true: it was for this window
    void refresh();                       // now and then

    bool ended() const { return m_ended; }

private:
    void open();
    void click(const EventRecord& event);
    void paint(bool window) const;
    void lines() const;
    Rect button(bool onScreen) const;
    bool covered() const;
    void drawOver();

    legacy::Screen::Banner m_banner;
    WindowPtr m_window = nullptr;
    ControlHandle m_end = nullptr;
    CGrafPort m_over = {}; // of the whole screen; a GrafPort where there are no colors
    bool m_overOpen = false;
    bool m_drawnOver = false;
    bool m_isOver = false;
    bool m_ended = false;
    unsigned long m_drawn = 0;
};

} // namespace updraft::macos9
