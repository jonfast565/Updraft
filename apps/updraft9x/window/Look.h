// +--------------------------------------------------------------------------------------------------+
// | File:        Look.h                                                                              |
// | Description: Windows draws the dialogs and all controls itself, as each version does.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

// Windows draws the dialogs and all controls itself, as each version does. Before Windows 95 it has a larger font and
// no tabs, so the program has templates of its own for it (window.rc).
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
};

} // namespace updraft::win9x
