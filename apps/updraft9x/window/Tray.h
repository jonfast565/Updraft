// +--------------------------------------------------------------------------------------------------+
// | File:        Tray.h                                                                              |
// | Description: The icon beside the clock.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

#include <shellapi.h>

namespace updraft::win9x
{

// The icon beside the clock. A left click tells the window WM_LBUTTONUP, a right click WM_RBUTTONUP, both as `message`.
class Tray
{
public:
    void add(HWND window, UINT message, HICON icon); // also after Windows' taskbar started again

    bool there() const { return m_there; }

    void say(const std::string& text);     // when the mouse rests on it
    void balloon(const std::string& text); // only where Windows has them (2000 and later)
    void remove();

private:
    BOOL tell(DWORD what);
    NOTIFYICONDATAA m_icon = {};
    bool m_there = false;
};

} // namespace updraft::win9x
