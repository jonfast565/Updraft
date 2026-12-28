// +--------------------------------------------------------------------------------------------------+
// | File:        ListLook.h                                                                          |
// | Description: The lists with columns, drawn by the program (LVS_OWNERDRAWFIXED): the first list   |
// |              controls mark only the first cell of the chosen row, and only later ones can be     |
// |              told otherwise.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <functional>
#include <string>
#include <vector>
#include <windows.h>

#include <commctrl.h>

namespace updraft::win9x
{

// The lists with columns, drawn by the program (LVS_OWNERDRAWFIXED): the first list controls mark only the first cell
// of the chosen row, and only later ones can be told otherwise.
class ListLook
{
public:
    static bool paint(const DRAWITEMSTRUCT& row); // for WM_DRAWITEM
    static void flatten(HWND list);               // before Windows 95: headings without edges
    static void notified(const NMHDR& what);      // the whole row answers a click, and is drawn again when it is chosen
    static void columns(HWND list,
                        const std::vector<int>& percents); // before rows come or go: with room for a scroll bar
    static void stretch(HWND list, int count);             // afterwards: the last column has what is left
    static std::string fitted(const std::string& text,
                              const std::function<bool(const std::string&)>& fits); // cut, with dots

private:
    // as far in as the headings
    static constexpr int kInset = 6;
    static constexpr int kPicture = 16;
    static int cell(const DRAWITEMSTRUCT& row, int column, RECT where);

    static bool report(HWND list)
    {
        return (GetWindowLongA(list, GWL_STYLE) & (LVS_TYPEMASK | LVS_OWNERDRAWFIXED)) ==
               (LVS_REPORT | LVS_OWNERDRAWFIXED);
    }

    static void clicked(HWND list);
    static LRESULT CALLBACK heard(HWND list, UINT message, WPARAM w, LPARAM l);
    static void heading(const DRAWITEMSTRUCT& item);
    static void drawHeadings(HWND list);    // by heading(), whichever there are now
    static inline WNDPROC s_list = nullptr; // the list's own
};

} // namespace updraft::win9x
