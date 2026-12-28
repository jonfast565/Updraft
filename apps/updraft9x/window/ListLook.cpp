#include "ListLook.h"

#include "Look.h"
#include "SystemDll.h"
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

bool ListLook::paint(const DRAWITEMSTRUCT& row)
{
    if (row.CtlType != ODT_LISTVIEW)
    {
        return false;
    }

    const LRESULT state = ask(row.hwndItem, LVM_GETITEMSTATE, row.itemID, LVIS_SELECTED | LVIS_FOCUSED);
    const bool chosen = state & LVIS_SELECTED;
    const bool active = GetFocus() == row.hwndItem;
    SetBkColor(row.hDC, GetSysColor(!chosen ? COLOR_WINDOW : active ? COLOR_HIGHLIGHT : COLOR_BTNFACE));
    SetTextColor(row.hDC, GetSysColor(!chosen ? COLOR_WINDOWTEXT : active ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT));

    RECT where = row.rcItem;
    for (int column = 0; const int width = int(ask(row.hwndItem, LVM_GETCOLUMNWIDTH, WPARAM(column))); ++column)
    {
        where.right = where.left + width;
        where.left = cell(row, column, where);
    }

    SetBkColor(row.hDC, GetSysColor(COLOR_WINDOW));
    SetTextColor(row.hDC, GetSysColor(COLOR_WINDOWTEXT));

    if (active && (state & LVIS_FOCUSED))
    {
        DrawFocusRect(row.hDC, &row.rcItem);
    }

    return true;
}

// One cell with its background; where the next one begins.
int ListLook::cell(const DRAWITEMSTRUCT& row, int column, RECT where)
{
    char buffer[512] = "";
    LVITEMA item = {};
    item.mask = LVIF_IMAGE;
    item.iItem = int(row.itemID);
    const auto pictures = reinterpret_cast<HIMAGELIST>(ask(row.hwndItem, LVM_GETIMAGELIST, LVSIL_SMALL));
    const bool pictured =
        column == 0 && pictures && ask(row.hwndItem, LVM_GETITEMA, 0, reinterpret_cast<LPARAM>(&item));
    item.iSubItem = column;
    item.pszText = buffer;
    item.cchTextMax = sizeof buffer;
    ask(row.hwndItem, LVM_GETITEMTEXTA, row.itemID, reinterpret_cast<LPARAM>(&item));
    const int left = where.left + (pictured ? 4 + kPicture + 4 : kInset);
    const auto fits = [&](const std::string& s)
    {
        SIZE size = {};
        GetTextExtentPointA(row.hDC, s.data(), int(s.size()), &size);
        return size.cx <= where.right - left - 4;
    };

    const std::string text = fitted(buffer, fits);
    TEXTMETRICA font = {};
    GetTextMetricsA(row.hDC, &font);
    ExtTextOutA(row.hDC, left, (where.top + where.bottom - int(font.tmHeight)) / 2, ETO_OPAQUE | ETO_CLIPPED, &where,
                text.data(), UINT(text.size()), nullptr);

    const auto draw = SystemDll::find<decltype(::ImageList_Draw)>("comctl32.dll", "ImageList_Draw");
    if (pictured && draw)
    {
        draw(pictures, item.iImage, row.hDC, where.left + 4, (where.top + where.bottom - kPicture) / 2, ILD_NORMAL);
    }

    return where.right;
}

void ListLook::flatten(HWND list)
{
    if (!Look::old())
    {
        return;
    }

    s_list = reinterpret_cast<WNDPROC>(GetWindowLongA(list, GWL_WNDPROC));
    SetWindowLongA(list, GWL_WNDPROC, reinterpret_cast<LONG>(&ListLook::heard));
}

// The headings ask the list, their parent, to draw them.
LRESULT CALLBACK ListLook::heard(HWND list, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_DRAWITEM && reinterpret_cast<const DRAWITEMSTRUCT*>(l)->CtlType == ODT_HEADER)
    {
        heading(*reinterpret_cast<const DRAWITEMSTRUCT*>(l));
        return TRUE;
    }

    const LRESULT answer = CallWindowProcA(s_list, list, message, w, l);

    if (message == LVM_INSERTCOLUMNA)
    {
        drawHeadings(list);
    }

    return answer;
}

void ListLook::drawHeadings(HWND list)
{
    const HWND headings = GetWindow(list, GW_CHILD);
    HDITEMA item = {};
    item.mask = HDI_FORMAT;

    for (int i = 0; headings && ask(headings, HDM_GETITEMA, WPARAM(i), reinterpret_cast<LPARAM>(&item)); ++i)
    {
        item.fmt |= HDF_OWNERDRAW;
        ask(headings, HDM_SETITEMA, WPARAM(i), reinterpret_cast<LPARAM>(&item));
    }
}

void ListLook::heading(const DRAWITEMSTRUCT& item)
{
    char text[80] = "";
    HDITEMA it = {};
    it.mask = HDI_TEXT;
    it.pszText = text;
    it.cchTextMax = sizeof text;
    ask(item.hwndItem, HDM_GETITEMA, item.itemID, reinterpret_cast<LPARAM>(&it));
    RECT all = item.rcItem;
    InflateRect(&all, 2, 2); // over the edges that were drawn already
    RECT line = all;
    line.top = item.rcItem.bottom;
    TEXTMETRICA font = {};
    GetTextMetricsA(item.hDC, &font);
    SetBkColor(item.hDC, GetSysColor(COLOR_WINDOW));
    SetTextColor(item.hDC, GetSysColor(COLOR_WINDOWTEXT));
    ExtTextOutA(item.hDC, item.rcItem.left + kInset, (item.rcItem.top + item.rcItem.bottom - int(font.tmHeight)) / 2,
                ETO_OPAQUE | ETO_CLIPPED, &all, text, UINT(lstrlenA(text)), nullptr);
    const HBRUSH ink = CreateSolidBrush(GetSysColor(COLOR_WINDOWFRAME));
    FillRect(item.hDC, &line, ink);
    DeleteObject(ink);
}

void ListLook::notified(const NMHDR& what)
{
    if (what.code != UINT(LVN_ITEMCHANGED) && what.code != UINT(NM_SETFOCUS) && what.code != UINT(NM_KILLFOCUS) &&
        what.code != UINT(NM_CLICK))
    {
        return;
    }

    if (!report(what.hwndFrom))
    {
        return;
    }

    if (what.code == UINT(NM_CLICK))
    {
        return clicked(what.hwndFrom);
    }

    if (what.code != UINT(LVN_ITEMCHANGED))
    {
        InvalidateRect(what.hwndFrom, nullptr, FALSE);
        return;
    }

    const int row = reinterpret_cast<const NMLISTVIEW&>(what).iItem;
    ask(what.hwndFrom, LVM_REDRAWITEMS, WPARAM(row), row);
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
