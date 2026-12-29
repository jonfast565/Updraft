#include "List.h"

#include "commctrl.h"
#include "ControlParts.h"
#include "Pictures.h"
#include "Row.h"

#include <cstdlib>
#include <cstring>

extern "C" void* malloc(std::size_t);
extern "C" void* realloc(void*, std::size_t);
extern "C" void free(void*);

namespace updraft::win16
{

namespace
{

constexpr int kHeadId = 0x7e00;

}

int List::headHigh()
{
    return (U16("GETDIALOGBASEUNITS")() >> 16) + 4;
}

List* List::of(HWND window)
{
    for (List& l : ControlParts::s_lists)
    {
        if (window && l.window == window)
        {
            return &l;
        }
    }

    return nullptr;
}

List* List::ofHead(HWND head, int* column)
{
    for (List& l : ControlParts::s_lists)
    {
        for (int i = 0; l.window && i < l.columns; ++i)
        {
            if (l.head[i] == head)
            {
                *column = i;

                return &l;
            }
        }
    }

    return nullptr;
}

List* List::open(HWND window, LONG style)
{
    for (List& l : ControlParts::s_lists)
    {
        if (l.remaking)
        {
            l.window = window;
            return &l;
        }
    }

    for (List& l : ControlParts::s_lists)
    {
        if (l.window)
        {
            continue;
        }

        std::memset(&l, 0, sizeof l);
        l.window = window;
        l.style = style;
        l.row = -1;
        l.drawn = true;
        l.wide = 100;
        l.high = 66;
        return &l;
    }

    return nullptr;
}

void List::opened()
{
    parent = GetParent(window);
    id = GetWindowLongA(window, GWL_ID);

    if (remaking)
    {
        return;
    }

    RECT at;

    U16("GETWINDOWRECT")(W(window), P(&at));

    const auto* small = reinterpret_cast<const std::int16_t*>(&at);

    whole = { small[0], small[1], small[2], small[3] };
    MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&whole), 2);
    visible = (style & WS_VISIBLE) != 0;
}

void List::closed()
{
    if (remaking)
    {
        return;
    }

    while (count > 0)
    {
        removeRow(count - 1);
    }

    free(rows);
    window = nullptr; // its labels are the dialog's, which ends them
}

void List::notify(int code, int item, UINT before, UINT after) const
{
    NMLISTVIEW what = {};

    what.hdr.hwndFrom = window;
    what.hdr.idFrom = UINT_PTR(id);
    what.hdr.code = UINT(code);
    what.iItem = item;
    what.uOldState = before;
    what.uNewState = after;
    what.uChanged = LVIF_STATE;

    SendMessageA(parent, WM_NOTIFY, WPARAM(id), reinterpret_cast<LPARAM>(&what));
}

void List::choose(int to)
{
    const int before = row;

    if (to == before)
    {
        return;
    }

    row = to;

    if (before >= 0)
    {
        notify(LVN_ITEMCHANGED, before, LVIS_SELECTED | LVIS_FOCUSED, 0);
    }

    if (to >= 0 && row == to)
    {
        notify(LVN_ITEMCHANGED, to, 0, LVIS_SELECTED | LVIS_FOCUSED);
    }
}

void List::chosen()
{
    choose(int(SendMessageA(window, LB_GETCURSEL, 0, 0)));
}

void List::key(int code)
{
    NMLVKEYDOWN what = {};

    what.hdr.hwndFrom = window;
    what.hdr.idFrom = UINT_PTR(id);
    what.hdr.code = UINT(LVN_KEYDOWN);
    what.wVKey = WORD(code);

    SendMessageA(parent, WM_NOTIFY, WPARAM(id), reinterpret_cast<LPARAM>(&what));
}

void List::clicked(int column)
{
    NMLISTVIEW what = {};

    what.hdr.hwndFrom = window;
    what.hdr.idFrom = UINT_PTR(id);
    what.hdr.code = UINT(LVN_COLUMNCLICK);
    what.iItem = -1;
    what.iSubItem = column;

    SetFocus(window);
    SendMessageA(parent, WM_NOTIFY, WPARAM(id), reinterpret_cast<LPARAM>(&what));
}

// One entry as the list box has it: the cells with tabs between them, each cut to its column.
void List::line(int number, char* to, std::size_t size) const
{
    const Row& r = rows[number];
    std::size_t at = 0;

    if (icons())
    {
        lstrcpynA(to, r.cell[0] ? r.cell[0] : "", int(size));
        return;
    }

    const HDC on = GetDC(window);

    for (int c = 0; c < columns; ++c)
    {
        const char* text = r.cell[c] ? r.cell[c] : "";
        int length = 0;

        while (text[length] && text[length] != '\n' && text[length] != '\r' && at + std::size_t(length) + 8 < size)
        {
            ++length;
        }

        const int all = length;

        const auto fits = [&](int extra)
        {
            SIZE s = {};

            GetTextExtentPointA(on, text, length, &s);
            return s.cx + extra <= width[c] - 6;
        };

        if (!fits(0))
        {
            while (length > 1 && !fits(12))
            {
                --length;
            }
        }

        for (int i = 0; i < length; ++i)
        {
            to[at++] = text[i] == '\t' ? ' ' : text[i];
        }

        for (int i = 0; length < all && i < 3; ++i)
        {
            to[at++] = '.';
        }

        if (c + 1 < columns)
        {
            to[at++] = '\t';
        }
    }

    to[at] = 0;
    ReleaseDC(window, on);
}

void List::stops() const
{
    int all[Row::kColumns];

    const int unit = int(U16("GETDIALOGBASEUNITS")() & 0xffff);
    int at = 0;
    for (int i = 0; i + 1 < columns; ++i)
    {
        at += width[i];
        all[i] = at * 4 / unit;
    }

    if (columns > 1)
    {
        SendMessageA(window, LB_SETTABSTOPS, WPARAM(columns - 1), reinterpret_cast<LPARAM>(all));
    }
}

void List::fill()
{
    static char text[1024];
    const int top = int(SendMessageA(window, LB_GETTOPINDEX, 0, 0));

    ControlParts::original(ControlParts::s_listBox, window, WM_SETREDRAW, FALSE, 0);
    SendMessageA(window, LB_RESETCONTENT, 0, 0);

    if (icons())
    {
        SendMessageA(window, LB_SETCOLUMNWIDTH, WPARAM(wide), 0);
    }
    else
    {
        stops();
    }

    for (int i = 0; i < count; ++i)
    {
        line(i, text, sizeof text);
        SendMessageA(window, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
    }

    if (top > 0 && top < count)
    {
        SendMessageA(window, LB_SETTOPINDEX, WPARAM(top), 0);
    }

    SendMessageA(window, LB_SETCURSEL, WPARAM(row), 0);
    ControlParts::original(ControlParts::s_listBox, window, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(window, nullptr, TRUE);
}

void List::redraw(bool is)
{
    drawn = is;

    if (is)
    {
        fill();
    }
}

void List::replace(int number)
{
    static char text[1024];

    if (!drawn)
    {
        return;
    }

    const LRESULT top = SendMessageA(window, LB_GETTOPINDEX, 0, 0);

    line(number, text, sizeof text);
    ControlParts::original(ControlParts::s_listBox, window, WM_SETREDRAW, FALSE, 0);
    SendMessageA(window, LB_DELETESTRING, WPARAM(number), 0);
    SendMessageA(window, LB_INSERTSTRING, WPARAM(number), reinterpret_cast<LPARAM>(text));
    SendMessageA(window, LB_SETCURSEL, WPARAM(row), 0);
    SendMessageA(window, LB_SETTOPINDEX, WPARAM(top), 0);
    ControlParts::original(ControlParts::s_listBox, window, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(window, nullptr, FALSE);
}

void List::set(int number, int column, const char* text)
{
    if (number < 0 || number >= count || column < 0 || column >= Row::kColumns)
    {
        return;
    }

    char*& cell = rows[number].cell[column];
    const std::size_t size = std::strlen(text) + 1;

    if (cell && !std::strcmp(cell, text))
    {
        return;
    }

    free(cell);
    cell = static_cast<char*>(malloc(size));

    if (cell)
    {
        std::memcpy(cell, text, size);
    }
}

int List::insert(const LVITEMA& c)
{
    if (count == room)
    {
        auto* more = static_cast<Row*>(realloc(rows, std::size_t(room + 64) * sizeof(Row)));

        if (!more)
        {
            return -1;
        }

        rows = more;
        room += 64;
    }

    const int at = c.iItem < count ? c.iItem : count;

    std::memmove(rows + at + 1, rows + at, std::size_t(count - at) * sizeof(Row));
    std::memset(rows + at, 0, sizeof(Row));
    ++count;
    row += row >= at;
    set(at, 0, c.pszText);
    rows[at].picture = c.mask & LVIF_IMAGE ? c.iImage : 0;

    if (drawn)
    {
        SendMessageA(window, LB_INSERTSTRING, WPARAM(at), reinterpret_cast<LPARAM>(""));
        replace(at);
    }

    return at;
}

void List::removeRow(int number)
{
    for (char*& cell : rows[number].cell)
    {
        free(cell);
    }

    std::memmove(rows + number, rows + number + 1, std::size_t(count - number - 1) * sizeof(Row));
    --count;
    row = row == number ? -1 : row > number ? row - 1 : row;
}

bool List::insertColumn(int at, const LVCOLUMNA& c)
{
    if (columns == Row::kColumns || at != columns)
    {
        return false;
    }

    const bool sorts = !(style & LVS_NOSORTHEADER);

    width[at] = c.mask & LVCF_WIDTH ? c.cx : 60;
    head[at] = CreateWindowExA(0, sorts ? "BUTTON" : "STATIC", c.pszText,
                               WS_CHILD | (sorts ? DWORD(BS_PUSHBUTTON) : DWORD(SS_LEFTNOWORDWRAP | SS_NOPREFIX)), 0, 0,
                               10, 10, parent, HMENU(kHeadId + int(this - ControlParts::s_lists) * Row::kColumns + at),
                               ControlParts::self(), nullptr);
    ++columns;
    arrange();
    return true;
}

bool List::removeColumn(int at)
{
    if (at < 0 || at >= columns)
    {
        return false;
    }

    DestroyWindow(head[at]);

    for (int i = at; i + 1 < columns; ++i)
    {
        head[i] = head[i + 1];
        width[i] = width[i + 1];
    }

    --columns;
    return true;
}

// The labels, and below them the list box.
void List::arrange()
{
    const bool labels = !icons() && columns > 0;
    const int high = labels ? headHigh() : 0;

    int x = int(whole.left) + 2;
    for (int i = 0; i < columns; ++i)
    {
        const int left = int(whole.right) - x;
        const int w = width[i] < left ? width[i] : left > 0 ? left : 0;

        U16("MOVEWINDOW")(W(head[i]), W(unsigned(x)), W(unsigned(whole.top)), W(unsigned(w)),
                          W(unsigned(high ? high : 1)), W(1u));
        U16("SHOWWINDOW")(W(head[i]), W(unsigned(visible && labels ? SW_SHOWNA : SW_HIDE)));
        x += width[i];
    }

    U16("MOVEWINDOW")(W(window), W(unsigned(whole.left)), W(unsigned(whole.top + high)),
                      W(unsigned(whole.right - whole.left)), W(unsigned(whole.bottom - whole.top - high)), W(1u));
}

void List::show(bool is)
{
    visible = is;

    for (int i = 0; i < columns; ++i)
    {
        U16("SHOWWINDOW")(W(head[i]), W(unsigned(is && !icons() ? SW_SHOWNA : SW_HIDE)));
    }
}

// 3.1 can't make a list box with pictures of one without: it is made again, in the same place and in the same order of
// the keys.
void List::remake(LONG to)
{
    const HWND before = GetWindow(window, GW_HWNDPREV);
    const bool focus = GetFocus() == window;
    const HWND old = window;

    remaking = true;
    style = to;
    DestroyWindow(old);
    window = nullptr;

    const HWND made = CreateWindowExA(0, ControlParts::kList, "",
                                      (DWORD(to) & 0xffff0000u & ~DWORD(WS_VISIBLE)) | (DWORD(to) & 0xffff) | WS_CHILD,
                                      0, 0, 10, 10, parent, HMENU(id), ControlParts::self(), nullptr);

    remaking = false;
    window = made;
    SetWindowPos(made, before, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    arrange();
    U16("SHOWWINDOW")(W(made), W(unsigned(visible ? SW_SHOWNA : SW_HIDE)));

    if (focus)
    {
        SetFocus(made);
    }

    if (drawn)
    {
        fill();
    }
}

LRESULT List::asked(UINT message, WPARAM w, LPARAM l)
{
    const int number = std::int16_t(w);
    const auto* item = reinterpret_cast<const LVITEMA*>(l);
    switch (message)
    {
    case LVM_GETITEMCOUNT:
        return count;
    case LVM_INSERTITEMA:
        return insert(*item);
    case LVM_SETITEMA:
    case LVM_SETITEMTEXTA:
    {
        const int at = message == LVM_SETITEMA ? item->iItem : number;

        set(at, item->iSubItem, item->pszText);

        if (at >= 0 && at < count)
        {
            replace(at);
        }

        return TRUE;
    }
    case LVM_DELETEITEM:
        if (number < 0 || number >= count)
        {
            return FALSE;
        }

        removeRow(number);

        if (drawn)
        {
            SendMessageA(window, LB_DELETESTRING, WPARAM(number), 0);
        }

        return TRUE;
    case LVM_DELETEALLITEMS:
        while (count > 0)
        {
            removeRow(count - 1);
        }

        row = -1;

        if (drawn)
        {
            SendMessageA(window, LB_RESETCONTENT, 0, 0);
        }

        return TRUE;
    case LVM_GETNEXTITEM:
        return row;
    case LVM_GETITEMSTATE:
        return number == row ? l & (LVIS_SELECTED | LVIS_FOCUSED) : 0;
    case LVM_SETITEMSTATE:
        if (!(item->stateMask & LVIS_SELECTED) || number >= count)
        {
            return FALSE;
        }

        if (item->state & LVIS_SELECTED ? number < 0 : number >= 0 && number != row)
        {
            return TRUE;
        }

        if (drawn)
        {
            SendMessageA(window, LB_SETCURSEL, item->state & LVIS_SELECTED ? WPARAM(number) : WPARAM(-1), 0);
        }

        choose(item->state & LVIS_SELECTED ? number : -1);
        return TRUE;
    case LVM_ENSUREVISIBLE:
        if (drawn && number == row)
        {
            SendMessageA(window, LB_SETCURSEL, w, 0); // which scrolls there
        }

        return TRUE;
    case LVM_INSERTCOLUMNA:
        return insertColumn(number, *reinterpret_cast<const LVCOLUMNA*>(l)) ? number : -1;
    case LVM_DELETECOLUMN:
        return removeColumn(number);
    case LVM_GETCOLUMNWIDTH:
        return number >= 0 && number < columns ? width[number] : 0;
    case LVM_SETCOLUMNWIDTH:
        if (number < 0 || number >= columns || icons())
        {
            return FALSE;
        }

        if (width[number] == std::int16_t(l))
        {
            return TRUE;
        }

        width[number] = std::int16_t(l);
        arrange();

        if (drawn && count)
        {
            fill();
        }

        return TRUE;
    case LVM_SETICONSPACING:
        wide = LOWORD(l);
        high = HIWORD(l);
        return MAKELONG(wide, high);
    case LVM_SETIMAGELIST:
        if (w == LVSIL_NORMAL)
        {
            pictures = reinterpret_cast<Pictures*>(l);
        }

        return 0;
    case LVM_GETTOPINDEX:
        return SendMessageA(window, LB_GETTOPINDEX, 0, 0);
    case LVM_GETITEMRECT:
        return SendMessageA(window, LB_GETITEMRECT, w, l) != LB_ERR;
    default:
        return 0;
    }
}

// An entry with its picture, as 3.1's list boxes let their owner draw it.
void List::draw(const std::uint8_t* item) const
{
    const auto* v = reinterpret_cast<const std::uint16_t*>(item);
    const int number = std::int16_t(v[2]);
    const HDC on = HDC(std::uint32_t(v[6]));
    const auto* r = reinterpret_cast<const std::int16_t*>(v + 7);
    const RECT at = { r[0], r[1], r[2], r[3] };
    const bool marked = (v[4] & ODS_SELECTED) != 0;

    if (number < 0 || number >= count)
    {
        return;
    }

    const HBRUSH paper = CreateSolidBrush(GetSysColor(COLOR_WINDOW));

    FillRect(on, &at, paper);
    DeleteObject(paper);

    const int picture = rows[number].picture;
    constexpr int kAbove = 2;
    const int side = pictures ? pictures->side : 32;

    if (pictures && picture >= 0 && picture < pictures->count)
    {
        const HDC from = CreateCompatibleDC(on);
        const HGDIOBJ before = SelectObject(from, pictures->all[picture]);

        BitBlt(on, int(at.left + at.right - side) / 2, int(at.top) + kAbove, side, side, from, 0, 0, SRCCOPY);
        SelectObject(from, before);
        DeleteDC(from);
    }

    RECT words = { at.left + 1, at.top + kAbove + side + 1, at.right - 1, at.bottom };
    const COLORREF ink = SetTextColor(on, GetSysColor(marked ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
    const COLORREF ground = G16("SETBKCOLOR")(W(on), L(GetSysColor(marked ? COLOR_HIGHLIGHT : COLOR_WINDOW)));

    DrawTextA(on, rows[number].cell[0] ? rows[number].cell[0] : "", -1, &words, DT_CENTER | DT_NOPREFIX);
    SetTextColor(on, ink);
    G16("SETBKCOLOR")(W(on), L(ground));

    if (v[4] & ODS_FOCUS)
    {
        U16("DRAWFOCUSRECT")(W(on), P(r));
    }
}

} // namespace updraft::win16

using namespace updraft::win16;
