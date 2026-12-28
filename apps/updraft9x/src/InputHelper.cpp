#include "InputHelper.h"

#include "../input16/input16.h"
#include "NtSystem.h"
#include "Win9xHost.h"

namespace updraft::win9x
{

HWND InputHelper::find()
{
    return FindWindowA(INPUT16_CLASS, nullptr);
}

HWND InputHelper::start()
{
    constexpr DWORD kPatience = 5000;

    constexpr UINT kStarted = 32; // Windows' own limit: less is an error
    const std::string program = NtSystem::shortPath(Win9xHost::programFolder() + "\\" INPUT16_FILE);
    if (program.empty() || WinExec(program.c_str(), SW_HIDE) < kStarted)
    {
        return nullptr;
    }

    HWND there = find();

    for (const DWORD began = GetTickCount(); !there && GetTickCount() - began < kPatience; there = find())
    {
        NtSystem::yield();
    }

    return there;
}

// It takes the last window it was told: one that a client left behind when it crashed works for this one now.
bool InputHelper::serves(HWND helper) const
{
    const LPARAM own = LPARAM(reinterpret_cast<ULONG_PTR>(m_own) & 0xFFFF);

    return helper && IsWindow(helper) && SendMessageA(helper, INPUT16_SERVE, INPUT16_VERSION, own) == INPUT16_THERE;
}

bool InputHelper::ready()
{
    if (m_failed)
    {
        return false;
    }

    if (!m_own)
    {
        m_own = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
    }

    if (serves(m_helper))
    {
        return true;
    }

    m_helper = find();

    if (serves(m_helper))
    {
        return true;
    }

    if (m_helper)
    {
        SendMessageA(m_helper, WM_CLOSE, 0, 0); // of another version
    }

    m_helper = start();
    m_failed = !serves(m_helper);
    return !m_failed;
}

bool InputHelper::mouse(DWORD what, LONG x, LONG y) const
{
    return m_helper && SendMessageA(m_helper, INPUT16_MOUSE, WPARAM(what), MAKELPARAM(x, y)) == 1;
}

bool InputHelper::key(BYTE key, BYTE scan, bool down, bool extended) const
{
    const WPARAM what = WPARAM(key | (down ? 0 : INPUT16_UP) | (extended ? INPUT16_EXTENDED : 0));

    return m_helper && SendMessageA(m_helper, INPUT16_KEY, what, scan) == 1;
}

void InputHelper::close()
{
    if (m_helper && IsWindow(m_helper))
    {
        SendMessageA(m_helper, WM_CLOSE, 0, 0);
    }

    if (m_own)
    {
        DestroyWindow(m_own);
    }

    m_helper = m_own = nullptr;
    m_failed = false;
}

} // namespace updraft::win9x
