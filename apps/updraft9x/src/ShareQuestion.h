// +--------------------------------------------------------------------------------------------------+
// | File:        ShareQuestion.h                                                                     |
// | Description: "Kim wants to see and control this screen": Deny is what Return and Escape do.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Screen.h"

#include <windows.h>

namespace updraft::win9x
{

// "Kim wants to see and control this screen": Deny is what Return and Escape do.
class ShareQuestion
{
public:
    static legacy::Screen::Answer ask(const legacy::Screen::Question& question);

private:
    explicit ShareQuestion(const legacy::Screen::Question& q)
        : m_question(q),
          m_began(GetTickCount())
    {}

    static INT_PTR CALLBACK received(HWND window, UINT message, WPARAM w, LPARAM l);
    void setUp();
    void count();
    int left() const; // seconds

    const legacy::Screen::Question& m_question;
    DWORD m_began;
    HWND m_window = nullptr;
};

} // namespace updraft::win9x
