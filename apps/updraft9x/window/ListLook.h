// +--------------------------------------------------------------------------------------------------+
// | File:        ListLook.h                                                                          |
// | Description: The lists with columns.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <functional>
#include <string>
#include <vector>
#include <windows.h>

#include <commctrl.h>

namespace updraft::win9x
{

// The lists with columns. Windows draws them. Here is what the first list controls leave to the program: a click beside
// the first cell, and columns as wide as the list.
class ListLook
{
public:
    static void wholeRows(HWND list);
    static void notified(const NMHDR& what); // the whole row answers a click
    static void columns(HWND list,
                        const std::vector<int>& percents); // before rows come or go: with room for a scroll bar
    static void stretch(HWND list, int count);             // afterwards: the last column has what is left
    static std::string fitted(const std::string& text,
                              const std::function<bool(const std::string&)>& fits); // cut, with dots

private:
    static bool report(HWND list) { return (GetWindowLongA(list, GWL_STYLE) & LVS_TYPEMASK) == LVS_REPORT; }

    static void clicked(HWND list);
};

} // namespace updraft::win9x
