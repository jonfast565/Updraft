#pragma once
#include "updraft/lite/Screen.h"

#include <windows.h>

namespace updraft::win9x {

// "Kim wants to see and control this screen": Deny is what Return and Escape do.
class ShareQuestion {
public:
    static lite::Screen::Answer ask(const lite::Screen::Question &question);

private:
    explicit ShareQuestion(const lite::Screen::Question &q) : m_question(q), m_began(GetTickCount()) {}
    static INT_PTR CALLBACK received(HWND window, UINT message, WPARAM w, LPARAM l);
    void setUp();
    void count();
    int left() const;   // seconds

    const lite::Screen::Question &m_question;
    DWORD m_began;
    HWND m_window = nullptr;
};

// Who sees this screen, above all other windows until the session is over, with the button that ends it. The mouse can move it.
class ShareBanner {
public:
    ~ShareBanner() { hide(); }
    void show(const lite::Screen::Banner &banner);
    void hide();
    void refresh();                        // it stays on top, and on the screen
    bool takes(MSG &message) const { return m_window && IsDialogMessageA(m_window, &message); }
    bool ended() const { return m_ended; }

private:
    static INT_PTR CALLBACK received(HWND window, UINT message, WPARAM w, LPARAM l);
    bool handle(UINT message, WPARAM w);
    void drag();
    void place(int x, int y);

    lite::Screen::Banner m_shown;
    HWND m_window = nullptr;
    POINT m_grip = {};                     // where in the window the mouse holds it
    DWORD m_raised = 0;
    bool m_ended = false;
};

} // namespace updraft::win9x
