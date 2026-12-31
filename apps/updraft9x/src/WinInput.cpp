#include "WinInput.h"

#include "NtSystem.h"
#include "SystemDll.h"
#include "updraft/desk/KeyMap.h"
#include "updraft/desk/WheelNotches.h"
#include "updraft/stuffit/Charset.h"

#include <cmath>
#include <vector>

namespace updraft::win9x
{

using desk::InputEvent;
using fleet::MouseButton;

namespace
{

using MouseEvent = void WINAPI(DWORD, DWORD, DWORD, DWORD, ULONG_PTR);
using KeyEvent = void WINAPI(BYTE, BYTE, DWORD, ULONG_PTR);
using SendAll = UINT WINAPI(UINT, INPUT*, int);

MouseEvent* mouseEvent()
{
    static MouseEvent* const event = SystemDll::find<MouseEvent>("user32.dll", "mouse_event");

    return event;
}

KeyEvent* keyEvent()
{
    static KeyEvent* const event = SystemDll::find<KeyEvent>("user32.dll", "keybd_event");

    return event;
}

} // namespace

bool WinInput::isOn(int toggle)
{
    return GetKeyState(toggle) & 1;
}

bool WinInput::byItself()
{
    return !NtSystem::win31() && mouseEvent() && keyEvent();
}

bool WinInput::there()
{
    return NtSystem::win31() ? m_helper.ready() : byItself();
}

bool WinInput::mouse(DWORD what, LONG x, LONG y, LONG data) const
{
    if (!byItself())
    {
        return m_helper.mouse(what, x, y);
    }

    mouseEvent()(what, DWORD(x), DWORD(y), DWORD(data), 0);
    return true;
}

bool WinInput::press(BYTE key, bool down, BYTE scan, bool extended) const
{
    if (!scan)
    {
        scan = BYTE(MapVirtualKeyA(key, 0));
    }

    if (!byItself())
    {
        return m_helper.key(key, scan, down, extended);
    }

    keyEvent()(key, scan, (down ? 0 : KEYEVENTF_KEYUP) | (extended ? KEYEVENTF_EXTENDEDKEY : 0), 0);
    return true;
}

bool WinInput::inject(const InputEvent& e, int width, int height)
{
    using Kind = InputEvent::Kind;

    const auto place = [](double part, int all)
    {
        return LONG((std::floor(part * (all - 1) + 0.5) + 0.5) * 65536 / all);
    };

    switch (e.kind)
    {
    case Kind::Move:
        return mouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, place(e.x, width), place(e.y, height));
    case Kind::Button:
        return button(e);
    case Kind::Scroll:
        return wheel(e);
    case Kind::Key:
        return key(e);
    case Kind::Text:
        return type(e.text);
    }

    return false;
}

bool WinInput::button(const InputEvent& e) const
{
    const bool swapped =
        GetSystemMetrics(SM_SWAPBUTTON); // it is the finger that counts there, not what the button does
    const bool left = (e.button == MouseButton::Left) != swapped;
    if (e.button == MouseButton::Left || e.button == MouseButton::Right)
    {
        return mouse(left ? (e.down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP)
                          : (e.down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP));
    }

    if (e.button == MouseButton::Middle)
    {
        return byItself() && mouse(e.down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP);
    }

    if (NtSystem::version() < 5)
    {
        return false;
    }

    return mouse(e.down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP, 0, 0,
                 e.button == MouseButton::Back ? XBUTTON1 : XBUTTON2);
}

bool WinInput::wheel(const InputEvent& e) const
{
    if (!byItself())
    {
        return false;
    }

    const DWORD version = GetVersion();
    if ((version & 0xff) == 4 && (version >> 8 & 0xff) < 10 && NtSystem::version() == 0)
    {
        return false; // Windows 95
    }

    if (e.dy != 0)
    {
        mouse(MOUSEEVENTF_WHEEL, 0, 0, LONG(-desk::WheelNotches::of(e.dy) * WHEEL_DELTA));
    }

    if (e.dx != 0 && NtSystem::version() >= 6)
    {
        mouse(0x1000, 0, 0, LONG(desk::WheelNotches::of(e.dx) * WHEEL_DELTA)); // MOUSEEVENTF_HWHEEL
    }

    return true;
}

// By place, as the agent does it; which key that is, this keyboard's layout says.
bool WinInput::key(const InputEvent& e)
{
    const auto scan = desk::KeyMap::windowsScan(e.usage);

    if (!scan || *scan >= m_down.size())
    {
        return false;
    }

    const BYTE now = keyOf(*scan);
    const BYTE k = !e.down && m_down[*scan] ? m_down[*scan] : now;

    if (!k)
    {
        return false;
    }

    m_down[*scan] = e.down ? k : 0;
    return press(k, e.down, BYTE(*scan & 0xFF), *scan & 0x100);
}

BYTE WinInput::keyOf(unsigned scan)
{
    static constexpr struct
    {
        unsigned scan;
        BYTE key;
    } kOthers[] =
    {
        { 0x45, VK_PAUSE },
        { 0x145, VK_NUMLOCK },
        { 0x137, VK_SNAPSHOT },
        { 0x135, VK_DIVIDE },
        { 0x11C, VK_RETURN },
        { 0x11D, VK_CONTROL },
        { 0x138, VK_MENU },
        { 0x152, VK_INSERT },
        { 0x153, VK_DELETE },
        { 0x147, VK_HOME },
        { 0x14F, VK_END },
        { 0x149, VK_PRIOR },
        { 0x151, VK_NEXT },
        { 0x14B, VK_LEFT },
        { 0x14D, VK_RIGHT },
        { 0x148, VK_UP },
        { 0x150, VK_DOWN },
        { 0x15B, VK_LWIN },
        { 0x15C, VK_RWIN },
        { 0x15D, VK_APPS }
    };

    for (const auto& other : kOthers)
    {
        if (other.scan == scan)
        {
            return other.key;
        }
    }

    if (scan >= 0x100)
    {
        return 0;
    }

    const BYTE digit = isOn(VK_NUMLOCK) ? padKeyOf(scan) : BYTE(0);

    return digit ? digit : BYTE(MapVirtualKeyA(scan, 1));
}

BYTE WinInput::padKeyOf(unsigned scan)
{
    static constexpr struct
    {
        unsigned scan;
        BYTE key;
    } kPad[] =
    {
        { 0x47, VK_NUMPAD7 },
        { 0x48, VK_NUMPAD8 },
        { 0x49, VK_NUMPAD9 },
        { 0x4B, VK_NUMPAD4 },
        { 0x4C, VK_NUMPAD5 },
        { 0x4D, VK_NUMPAD6 },
        { 0x4F, VK_NUMPAD1 },
        { 0x50, VK_NUMPAD2 },
        { 0x51, VK_NUMPAD3 },
        { 0x52, VK_NUMPAD0 },
        { 0x53, VK_DECIMAL }
    };

    for (const auto& place : kPad)
    {
        if (place.scan == scan)
        {
            return place.key;
        }
    }

    return 0;
}

bool WinInput::type(const std::string& text) const
{
    if (NtSystem::version() >= 5)
    {
        return typeUnicode(text);
    }

    for (const char c : legacy::Charset::fromUtf8(text, legacy::Charset::Name::Windows1252))
    {
        if (!typeOne(c))
        {
            return false;
        }
    }

    return true;
}

bool WinInput::typeUnicode(const std::string& text)
{
    const auto send = SystemDll::find<SendAll>("user32.dll", "SendInput");
    std::vector<wchar_t> wide(text.size() + 1);
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), int(wide.size()));

    if (!send)
    {
        return false;
    }

    for (int i = 0; i < n; ++i)
    {
        const bool line = wide[i] == L'\n' || wide[i] == L'\r';
        INPUT both[2] = {};

        for (INPUT& in : both)
        {
            in.type = INPUT_KEYBOARD;
            in.ki.wVk = line ? VK_RETURN : 0;
            in.ki.wScan = line ? 0x1C : wide[i];
            in.ki.dwFlags = line ? 0 : KEYEVENTF_UNICODE;
        }

        both[1].ki.dwFlags |= KEYEVENTF_KEYUP;

        if (send(2, both, sizeof(INPUT)) != 2)
        {
            return false;
        }
    }

    return true;
}

// Before Windows 2000: with the keys that have it, else by its number.
bool WinInput::typeOne(char c) const
{
    if (c == '\n' || c == '\r')
    {
        return press(VK_RETURN, true) && press(VK_RETURN, false);
    }

    const SHORT at = VkKeyScanA(c);
    const BYTE k = BYTE(at & 0xFF);
    const int with = at >> 8 & 0xFF;

    const bool dead = MapVirtualKeyA(k, 2) & 0x80008000;
    if (at == -1 || with > 1 || dead)
    {
        return typeByNumber(static_cast<unsigned char>(c));
    }

    const bool shift = bool(with) != (IsCharAlphaA(c) && isOn(VK_CAPITAL));

    if (shift)
    {
        press(VK_SHIFT, true);
    }

    const bool done = press(k, true) && press(k, false);

    if (shift)
    {
        press(VK_SHIFT, false);
    }

    return done;
}

// Alt and 0nnn on the number pad.
bool WinInput::typeByNumber(unsigned char c) const
{
    if (c < 0x20)
    {
        return true;
    }

    press(VK_MENU, true);

    for (const int digit : { 0, c / 100, c / 10 % 10, c % 10 })
    {
        press(BYTE(VK_NUMPAD0 + digit), true);
        press(BYTE(VK_NUMPAD0 + digit), false);
    }

    return press(VK_MENU, false);
}

} // namespace updraft::win9x
