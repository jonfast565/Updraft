// +--------------------------------------------------------------------------------------------------+
// | File:        InputHelper.h                                                                       |
// | Description: updinput.exe beside this program (input16/): on Windows 3.1 only a 16-bit program   |
// |              reaches what the mouse's and the keyboard's drivers call.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

// updinput.exe beside this program (input16/): on Windows 3.1 only a 16-bit program reaches what the mouse's and the
// keyboard's drivers call. It lives as long as a session, and ends by itself soon after this program is gone.
class InputHelper
{
public:
    InputHelper() = default;

    ~InputHelper() { close(); }

    InputHelper(const InputHelper&) = delete;
    InputHelper& operator=(const InputHelper&) = delete;

    bool ready();                                 // it answered just now; the first time, it is started
    bool mouse(DWORD what, LONG x, LONG y) const; // false: it refused
    bool key(BYTE key, BYTE scan, bool down, bool extended) const;
    void close(); // it lets go of what is still down

private:
    static HWND find();
    static HWND start();
    bool serves(HWND helper) const;

    HWND m_helper = nullptr;
    HWND m_own = nullptr;  // never shown; by this it knows that this program is still there
    bool m_failed = false; // not tried again before the next session
};

} // namespace updraft::win9x
