#include "Tray.h"

#include "NtSystem.h"
#include "SystemDll.h"

#include <cstring>

namespace updraft::win9x
{

namespace
{

// Windows 95 and NT 4 know only the first part of the record, and refuse a longer one.
constexpr DWORD kOldSize = offsetof(NOTIFYICONDATAA, szTip) + 64;
constexpr DWORD kBalloonSize = offsetof(NOTIFYICONDATAA, guidItem);

template <std::size_t N>
void put(char (&to)[N], const std::string& text, std::size_t most = N)
{
    const std::size_t n = text.copy(to, most - 1);

    to[n] = 0;
}

} // namespace

BOOL Tray::tell(DWORD what)
{
    m_icon.cbSize = UPDRAFT_NT_BALLOONS && NtSystem::version() >= 5 ? kBalloonSize : kOldSize;

    const auto notify =
        SystemDll::find<decltype(::Shell_NotifyIconA)>("shell32.dll", "Shell_NotifyIconA"); // from 95 and NT 4 on

    return notify && notify(what, &m_icon);
}

void Tray::add(HWND window, UINT message, HICON icon)
{
    m_icon.hWnd = window;
    m_icon.uID = 1;
    m_icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    m_icon.uCallbackMessage = message;
    m_icon.hIcon = icon;

    if (!m_icon.szTip[0])
    {
        put(m_icon.szTip, "Updraft");
    }

    m_there = tell(NIM_ADD);
}

void Tray::say(const std::string& text)
{
    put(m_icon.szTip, "Updraft: " + text, 64);
    m_icon.uFlags = NIF_TIP;

    if (m_there)
    {
        tell(NIM_MODIFY);
    }
}

void Tray::balloon(const std::string& text)
{
    if (!m_there || !UPDRAFT_NT_BALLOONS || NtSystem::version() < 5)
    {
        return;
    }

    m_icon.uFlags = NIF_INFO;
    m_icon.dwInfoFlags = NIIF_INFO;
    m_icon.uTimeout = 10 * 1000;
    put(m_icon.szInfoTitle, "Updraft");
    put(m_icon.szInfo, text);
    tell(NIM_MODIFY);
}

void Tray::remove()
{
    if (m_there)
    {
        tell(NIM_DELETE);
    }

    m_there = false;
}

} // namespace updraft::win9x
