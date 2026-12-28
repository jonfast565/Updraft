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

// Dialogs are gray with sunken fields by themselves from Windows 95 on. Before it they are white with thin black frames
// and the system's own bold font: the program colors them, and has a template of its own for each (window.rc).
class Look
{
public:
    // Windows 3.1 and NT 3.x
    static bool old()
    {
#ifdef UPDRAFT_TEST_WIN31 // to see on Windows 95 what 3.1 shows
        return true;
#else
        return (GetVersion() & 0xff) < 4;
#endif
    }

    static constexpr int kOldDialog = 20; // each dialog has one with a number so much higher for them

    static const char* dialog(int id) { return MAKEINTRESOURCEA(old() ? id + kOldDialog : id); }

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
        static const HBRUSH white = old() ? CreateSolidBrush(GetSysColor(COLOR_WINDOW)) : nullptr;

        if (white)
        {
            SetBkColor(on, GetSysColor(COLOR_WINDOW));
            SetTextColor(on, GetSysColor(COLOR_WINDOWTEXT));
        }

        return white;
    }
};

} // namespace updraft::win9x
