// +--------------------------------------------------------------------------------------------------+
// | File:        ShareBanner.h                                                                       |
// | Description: Who sees this screen, above all other windows until the session is over, with the   |
// |              button that ends it.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Screen.h"

#include <windows.h>

namespace updraft::win9x
{

// Who sees this screen, above all other windows until the session is over, with the button that ends it. The mouse can
// move it.
class ShareBanner
{
public:
    ~ShareBanner() { hide(); }

    void show(const legacy::Screen::Banner& banner);
    void hide();
    void refresh(); // it stays on top, and on the screen

    bool takes(MSG& message) const { return m_window && IsDialogMessageA(m_window, &message); }

    bool ended() const { return m_ended; }

private:
    static INT_PTR CALLBACK received(HWND window, UINT message, WPARAM w, LPARAM l);
    bool handle(UINT message, WPARAM w);
    void drag();
    void place(int x, int y);

    legacy::Screen::Banner m_shown;
    HWND m_window = nullptr;
    POINT m_grip = {}; // where in the window the mouse holds it
    DWORD m_raised = 0;
    bool m_ended = false;
};

} // namespace updraft::win9x
