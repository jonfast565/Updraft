#include "Notepad.h"

#include "support/Wait.h"

#include <windows.h>
#include <shellapi.h>

namespace updraft
{

Notepad::Notepad()
{
    ShellExecuteW(nullptr, L"open", L"notepad.exe", nullptr, nullptr, SW_SHOWNORMAL);

    const auto isThere = [this]
    {
        m_window = FindWindowW(L"Notepad", nullptr);
        m_text = nullptr;
        EnumChildWindows(m_window, &Notepad::look, LPARAM(this));

        if (m_window && GetForegroundWindow() != m_window)
        {
            bringForward();
        }

        return m_window && m_text && GetForegroundWindow() == m_window;
    };

    m_ready = test::Wait::until(isThere, 20000);
}

void Notepad::bringForward() const
{
    INPUT nothing[2] = {};

    nothing[0].type = nothing[1].type = INPUT_KEYBOARD;
    nothing[0].ki.wVk = nothing[1].ki.wVk = 0xE8; // assigned to nothing
    nothing[1].ki.dwFlags = KEYEVENTF_KEYUP;

    SendInput(2, nothing, sizeof(INPUT));
    SetForegroundWindow(m_window);
}

} // namespace updraft
