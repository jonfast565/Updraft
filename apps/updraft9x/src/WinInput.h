#pragma once
#include "updraft/desk/Types.h"

#include <array>
#include <string>
#include <windows.h>

namespace updraft::win9x {

// The viewer's mouse and keys, given to Windows as if they came from this computer's own.
class WinInput {
public:
    static bool there();                   // Windows 3.1 has nothing for it
    bool inject(const desk::InputEvent &event, int width, int height);   // false: this Windows can't do that

private:
    static void mouse(DWORD what, LONG x = 0, LONG y = 0, LONG data = 0);
    static void press(BYTE key, bool down, BYTE scan = 0, bool extended = false);
    static bool button(const desk::InputEvent &e);
    static bool wheel(const desk::InputEvent &e);
    bool key(const desk::InputEvent &e);
    static BYTE keyOf(unsigned scan);
    static bool type(const std::string &text);
    static bool typeUnicode(const std::string &text);
    static void typeOne(char c);           // of Windows' own characters
    static void typeByNumber(unsigned char c);

    std::array<BYTE, 0x200> m_down = {};   // the key that a place on the keyboard was when it went down
};

} // namespace updraft::win9x
