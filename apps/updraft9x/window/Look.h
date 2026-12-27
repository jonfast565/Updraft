// +--------------------------------------------------------------------------------------------------+
// | File:        Look.h                                                                              |
// | Description: Dialogs are gray with sunken fields by themselves from Windows 95 on.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

// Dialogs are gray with sunken fields by themselves from Windows 95 on. Before it they are white, and the program
// colors them.
class Look
{
public:
    static bool old() { return (GetVersion() & 0xff) < 4; }

    static void sink(HWND field) // plain dialog templates, the only ones that Windows 3.1 reads, cannot say it
    {
        if (old())
        {
            return;
        }

        SetWindowLongA(field, GWL_STYLE, GetWindowLongA(field, GWL_STYLE) & ~long(WS_BORDER));
        SetWindowLongA(field, GWL_EXSTYLE, GetWindowLongA(field, GWL_EXSTYLE) | WS_EX_CLIENTEDGE);
        SetWindowPos(field, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }

    static bool colors(UINT message)
    {
        return message == WM_CTLCOLORDLG || message == WM_CTLCOLORSTATIC || message == WM_CTLCOLORBTN;
    }

    static HBRUSH paper(HDC on) // null: as Windows does it
    {
        static const HBRUSH gray = old() ? CreateSolidBrush(GetSysColor(COLOR_BTNFACE)) : nullptr;

        if (gray)
        {
            SetBkColor(on, GetSysColor(COLOR_BTNFACE));
        }

        return gray;
    }
};

} // namespace updraft::win9x
