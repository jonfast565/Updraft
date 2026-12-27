// +--------------------------------------------------------------------------------------------------+
// | File:        WinInput.h                                                                          |
// | Description: The viewer's mouse and keys, given to Windows as if they came from this computer's  |
// |              own.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InputHelper.h"
#include "updraft/desk/InputEvent.h"

#include <array>
#include <string>
#include <windows.h>

namespace updraft::win9x
{

// The viewer's mouse and keys, given to Windows as if they came from this computer's own.
class WinInput
{
public:
    bool there(); // on Windows 3.1 this starts the program that can do it

    void end() { m_helper.close(); }

    bool inject(const desk::InputEvent& event, int width, int height); // false: this Windows can't do that

private:
    static bool isOn(int toggle);

    static bool byItself(); // Windows has functions for it
    bool mouse(DWORD what, LONG x = 0, LONG y = 0, LONG data = 0) const;
    bool press(BYTE key, bool down, BYTE scan = 0, bool extended = false) const;
    bool button(const desk::InputEvent& e) const;
    bool wheel(const desk::InputEvent& e) const;
    bool key(const desk::InputEvent& e);
    static BYTE keyOf(unsigned scan);
    static BYTE padKeyOf(unsigned scan); // of the number pad while Num Lock is on, 0 = not one of it
    bool type(const std::string& text) const;
    static bool typeUnicode(const std::string& text);
    bool typeOne(char c) const; // of Windows' own characters
    bool typeByNumber(unsigned char c) const;

    InputHelper m_helper;
    std::array<BYTE, 0x200> m_down = {}; // the key that a place on the keyboard was when it went down
};

} // namespace updraft::win9x
