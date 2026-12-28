// +--------------------------------------------------------------------------------------------------+
// | File:        PageRow.h                                                                           |
// | Description: The pages of the window: tabs from Windows 95 on, a row of buttons before it, of    |
// |              which the open page's stays pressed.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

// The pages of the window: tabs from Windows 95 on, a row of buttons before it, of which the open page's stays pressed.
class PageRow
{
public:
    static void setUp(HWND window);
    static void show(HWND window, int page);
    static int pageOf(int button); // -1 = it is none of them
};

} // namespace updraft::win9x
