#include "ListLook.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::win9x
{

namespace
{

LRESULT ask(HWND list, UINT message, WPARAM w = 0, LPARAM l = 0)
{
    return SendMessageA(list, message, w, l);
}

}

std::string ListLook::fitted(const std::string& text, const std::function<bool(const std::string&)>& fits)
{
    std::string out = text;

    for (std::size_t n = text.size(); n > 1 && !fits(out);)
    {
        out = base::Text::trimmed(text.substr(0, --n)) + "...";
    }

    return out;
}

// The whole chosen row is marked where the list control can (from its version 4.70 on), else only its first cell.
void ListLook::wholeRows(HWND list)
{
    ask(list, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT, LVS_EX_FULLROWSELECT);
}

void ListLook::notified(const NMHDR& what)
{
    if (what.code == UINT(NM_CLICK) && report(what.hwndFrom))
    {
        clicked(what.hwndFrom);
    }
}

void ListLook::clicked(HWND list)
{
    const DWORD at = GetMessagePos();
    POINT point = { short(LOWORD(at)), short(HIWORD(at)) };

    ScreenToClient(list, &point);

    const int first = int(ask(list, LVM_GETTOPINDEX));
    RECT top = { LVIR_BOUNDS, 0, 0, 0 };

    if (!ask(list, LVM_GETITEMRECT, WPARAM(first), reinterpret_cast<LPARAM>(&top)) || point.y < top.top ||
        top.bottom <= top.top)
    {
        return;
    }

    const int row = first + int((point.y - top.top) / (top.bottom - top.top));

    if (row >= int(ask(list, LVM_GETITEMCOUNT)) || ask(list, LVM_GETITEMSTATE, WPARAM(row), LVIS_SELECTED))
    {
        return;
    }

    LVITEMA chosen = {};
    chosen.state = chosen.stateMask = LVIS_SELECTED | LVIS_FOCUSED;

    ask(list, LVM_SETITEMSTATE, WPARAM(row), reinterpret_cast<LPARAM>(&chosen));
}

void ListLook::columns(HWND list, const std::vector<int>& percents)
{
    RECT all;

    GetWindowRect(list, &all);

    const int width = int(all.right - all.left) - 2 * GetSystemMetrics(SM_CXEDGE) - GetSystemMetrics(SM_CXVSCROLL);
    for (std::size_t i = 0; i < percents.size(); ++i)
    {
        ask(list, LVM_SETCOLUMNWIDTH, i, MAKELPARAM(width * percents[i] / 100, 0));
    }
}

void ListLook::stretch(HWND list, int count)
{
    RECT inside;

    GetClientRect(list, &inside);

    int left = int(inside.right);

    for (int i = 0; i + 1 < count; ++i)
    {
        left -= int(ask(list, LVM_GETCOLUMNWIDTH, WPARAM(i)));
    }

    if (count > 0 && left > 0)
    {
        ask(list, LVM_SETCOLUMNWIDTH, WPARAM(count - 1), MAKELPARAM(left, 0));
    }
}

} // namespace updraft::win9x
