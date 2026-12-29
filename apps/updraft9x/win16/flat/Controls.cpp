#include "Controls.h"

#include <cstdlib>
#include <cstring>

#include <commctrl.h>

extern "C" void* malloc(std::size_t);
extern "C" void* realloc(void*, std::size_t);
extern "C" void free(void*);

namespace updraft::win16
{

namespace
{

constexpr int kColumns = 8;
constexpr int kLists = 6;
constexpr int kHeadId = 0x7e00;
constexpr int kStyleAt = 18; // in 3.1's CREATESTRUCT, whose handles and numbers have two bytes
constexpr const char* kList = "SysListView32";
constexpr const char* kBar = "msctls_progress32";

std::uint32_t s_listBox = 0; // the procedure of 3.1's own class
std::uint32_t s_static = 0;

HINSTANCE self() { return HINSTANCE(std::uint32_t(Near::boot().instance)); }

LRESULT original(std::uint32_t procedure, HWND window, UINT message, WPARAM w, LPARAM l);

struct Pictures
{
    int side;
    int count;
    HBITMAP all[96];
};

struct Row
{
    char* cell[kColumns];
    int picture;
};

class List
{
public:
    static List* of(HWND window);
    static List* ofHead(HWND head, int* column);
    static List* open(HWND window, LONG style);

    LRESULT asked(UINT message, WPARAM w, LPARAM l);
    void opened();
    void closed();
    void chosen();
    void key(int code);
    void clicked(int column);
    void draw(const std::uint8_t* item) const;
    void notify(int code, int row, UINT before, UINT after) const;
    void arrange();
    void show(bool is);
    void remake(LONG style);
    void fill();
    void redraw(bool is);

    HWND window;
    HWND parent;
    int id;
    LONG style;  // as the program knows it
    RECT whole;  // with the labels, in the parent
    bool visible;
    bool remaking;
    int wide, high; // of an entry with its picture
    int columns;
    int width[kColumns];
    HWND head[kColumns];
    Row* rows;
    int count, room;
    int row;     // the chosen one
    bool drawn;
    Pictures* pictures;

private:
    bool icons() const { return (style & LVS_TYPEMASK) == LVS_ICON; }
    int insert(const LVITEMA& cell);
    void set(int row, int column, const char* text);
    void removeRow(int row);
    void choose(int row);
    void line(int row, char* to, std::size_t size) const;
    void replace(int row);
    void stops() const;
    bool insertColumn(int at, const LVCOLUMNA& c);
    bool removeColumn(int at);
};

List s_lists[kLists];

int headHigh() { return (U16("GETDIALOGBASEUNITS")() >> 16) + 4; }

List* List::of(HWND window)
{
    for (List& l : s_lists)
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
    for (List& l : s_lists)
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
    for (List& l : s_lists)
    {
        if (l.remaking)
        {
            l.window = window;
            return &l;
        }
    }

    for (List& l : s_lists)
    {
        if (!l.window)
        {
            std::memset(&l, 0, sizeof l);
            l.window = window;
            l.style = style;
            l.row = -1;
            l.drawn = true;
            l.wide = 100;
            l.high = 66;
            return &l;
        }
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
    int all[kColumns];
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

    U16("SENDMESSAGE")(W(window), W(unsigned(WM_SETREDRAW)), W(0u), L(0));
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
    original(s_listBox, window, WM_SETREDRAW, TRUE, 0);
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
    original(s_listBox, window, WM_SETREDRAW, FALSE, 0);
    SendMessageA(window, LB_DELETESTRING, WPARAM(number), 0);
    SendMessageA(window, LB_INSERTSTRING, WPARAM(number), reinterpret_cast<LPARAM>(text));
    SendMessageA(window, LB_SETCURSEL, WPARAM(row), 0);
    SendMessageA(window, LB_SETTOPINDEX, WPARAM(top), 0);
    original(s_listBox, window, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(window, nullptr, FALSE);
}

void List::set(int number, int column, const char* text)
{
    if (number < 0 || number >= count || column < 0 || column >= kColumns)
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
    if (columns == kColumns || at != columns)
    {
        return false;
    }

    const bool sorts = !(style & LVS_NOSORTHEADER);

    width[at] = c.mask & LVCF_WIDTH ? c.cx : 60;
    head[at] = CreateWindowExA(0, sorts ? "BUTTON" : "STATIC", c.pszText, WS_CHILD | (sorts ? DWORD(BS_PUSHBUTTON) : DWORD(SS_LEFTNOWORDWRAP | SS_NOPREFIX)),
                               0, 0, 10, 10, parent, HMENU(kHeadId + int(this - s_lists) * kColumns + at), self(), nullptr);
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

        U16("MOVEWINDOW")(W(head[i]), W(unsigned(x)), W(unsigned(whole.top)), W(unsigned(w)), W(unsigned(high ? high : 1)), W(1u));
        U16("SHOWWINDOW")(W(head[i]), W(unsigned(visible && labels ? SW_SHOWNA : SW_HIDE)));
        x += width[i];
    }

    U16("MOVEWINDOW")(W(window), W(unsigned(whole.left)), W(unsigned(whole.top + high)), W(unsigned(whole.right - whole.left)), W(unsigned(whole.bottom - whole.top - high)), W(1u));
}

void List::show(bool is)
{
    visible = is;

    for (int i = 0; i < columns; ++i)
    {
        U16("SHOWWINDOW")(W(head[i]), W(unsigned(is && !icons() ? SW_SHOWNA : SW_HIDE)));
    }
}

// 3.1 can't make a list box with pictures of one without: it is made again, in the same place and in the same order of the keys.
void List::remake(LONG to)
{
    const HWND before = GetWindow(window, GW_HWNDPREV);
    const bool focus = GetFocus() == window;
    const HWND old = window;

    remaking = true;
    style = to;
    DestroyWindow(old);
    window = nullptr;

    const HWND made = CreateWindowExA(0, kList, "", (DWORD(to) & 0xffff0000u & ~DWORD(WS_VISIBLE)) | (DWORD(to) & 0xffff) | WS_CHILD, 0, 0, 10, 10, parent, HMENU(id), self(), nullptr);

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
        if (at >= 0 && at < count) replace(at);
        return TRUE;
    }
    case LVM_DELETEITEM:
        if (number < 0 || number >= count) return FALSE;
        removeRow(number);
        if (drawn) SendMessageA(window, LB_DELETESTRING, WPARAM(number), 0);
        return TRUE;
    case LVM_DELETEALLITEMS:
        while (count > 0) removeRow(count - 1);
        row = -1;
        if (drawn) SendMessageA(window, LB_RESETCONTENT, 0, 0);
        return TRUE;
    case LVM_GETNEXTITEM:
        return row;
    case LVM_GETITEMSTATE:
        return number == row ? l & (LVIS_SELECTED | LVIS_FOCUSED) : 0;
    case LVM_SETITEMSTATE:
        if (!(item->stateMask & LVIS_SELECTED) || number >= count) return FALSE;
        if (item->state & LVIS_SELECTED ? number < 0 : number >= 0 && number != row) return TRUE;
        if (drawn) SendMessageA(window, LB_SETCURSEL, item->state & LVIS_SELECTED ? WPARAM(number) : WPARAM(-1), 0);
        choose(item->state & LVIS_SELECTED ? number : -1);
        return TRUE;
    case LVM_ENSUREVISIBLE:
        if (drawn && number == row) SendMessageA(window, LB_SETCURSEL, w, 0); // which scrolls there
        return TRUE;
    case LVM_INSERTCOLUMNA:
        return insertColumn(number, *reinterpret_cast<const LVCOLUMNA*>(l)) ? number : -1;
    case LVM_DELETECOLUMN:
        return removeColumn(number);
    case LVM_GETCOLUMNWIDTH:
        return number >= 0 && number < columns ? width[number] : 0;
    case LVM_SETCOLUMNWIDTH:
        if (number < 0 || number >= columns || icons()) return FALSE;
        if (width[number] == std::int16_t(l)) return TRUE;
        width[number] = std::int16_t(l);
        arrange();
        if (drawn && count) fill();
        return TRUE;
    case LVM_SETICONSPACING:
        wide = LOWORD(l);
        high = HIWORD(l);
        return MAKELONG(wide, high);
    case LVM_SETIMAGELIST:
        if (w == LVSIL_NORMAL) pictures = reinterpret_cast<Pictures*>(l);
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

LRESULT original(std::uint32_t procedure, HWND window, UINT message, WPARAM w, LPARAM l)
{
    return LRESULT(U16("CALLWINDOWPROC")(L(procedure), W(window), W(message), W(w), L(std::uint32_t(l))));
}

// While a window is made, its style stands in a CREATESTRUCT, too, and only there whether it is to be seen.
LONG styleOf(LPARAM l)
{
    LONG style;

    std::memcpy(&style, static_cast<char*>(Near::flat(std::uint32_t(l))) + kStyleAt, 4);
    return style;
}

void setStyleOf(HWND window, LPARAM l, LONG style)
{
    U16("SETWINDOWLONG")(W(window), W(unsigned(GWL_STYLE)), L(std::uint32_t(style) & ~std::uint32_t(WS_VISIBLE)));
    std::memcpy(static_cast<char*>(Near::flat(std::uint32_t(l))) + kStyleAt, &style, 4);
}

LRESULT CALLBACK listProcedure(HWND window, UINT message, WPARAM w, LPARAM l)
{
    List* list = List::of(window);

    if (message == WM_NCCREATE)
    {
        const LONG style = styleOf(l);
        const bool icons = (style & LVS_TYPEMASK) == LVS_ICON;
        const LONG own = LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_WANTKEYBOARDINPUT |
                         (icons ? LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_MULTICOLUMN | WS_HSCROLL : LBS_USETABSTOPS | WS_VSCROLL);

        List::open(window, style);
        setStyleOf(window, l, (style & LONG(0xffff0000) & ~(WS_HSCROLL | WS_VSCROLL)) | own);
    }

    const LRESULT out = list && message >= LVM_FIRST && message < LVM_FIRST + 0x100 ? list->asked(message, w, l)
                        : list && message == WM_SETREDRAW                          ? (list->redraw(w != 0), 0)
                                                                                    : original(s_listBox, window, message, w, l);

    if (message == WM_CREATE && list)
    {
        list->opened();
    }

    if (message == WM_DESTROY && list)
    {
        list->closed();
    }

    return out;
}

struct Bar
{
    HWND window;
    HWND done;
    int at;
};

Bar s_bars[6];

LRESULT CALLBACK barProcedure(HWND window, UINT message, WPARAM w, LPARAM l)
{
    Bar* bar = nullptr;

    for (Bar& b : s_bars)
    {
        if (b.window == window || (!bar && !b.window && message == WM_NCCREATE))
        {
            bar = &b;
        }
    }

    if (message == WM_NCCREATE && bar)
    {
        const LONG style = styleOf(l);

        *bar = { window, nullptr, 0 };
        setStyleOf(window, l, (style & LONG(0xffff0000)) | SS_BLACKFRAME);
    }

    if (bar && (message == PBM_SETPOS || message == PBM_STEPIT))
    {
        RECT all;
        const int to = message == PBM_SETPOS ? int(w) : bar->at >= 100 ? 0 : bar->at + 10;

        GetClientRect(window, &all);

        if (!bar->done)
        {
            bar->done = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_BLACKRECT, 0, 0, 0, 0, window, HMENU(1), self(), nullptr);
        }

        if (to != bar->at || to == 0)
        {
            bar->at = to > 100 ? 100 : to;
            MoveWindow(bar->done, 2, 2, int(all.right - 4) * bar->at / 100, int(all.bottom) - 4, TRUE);
            UpdateWindow(window);
        }

        return 0;
    }

    if (message == WM_DESTROY && bar)
    {
        bar->window = nullptr;
    }

    return message >= WM_USER ? 0 : original(s_static, window, message, w, l);
}

std::uint32_t procedureOf(const char* kind, WNDCLASSA* like)
{
    std::uint16_t c[13] = {};

    U16("GETCLASSINFO")(W(0u), P(kind), P(c));
    like->style = c[0] & ~CS_GLOBALCLASS;
    like->cbClsExtra = c[3];
    like->cbWndExtra = c[4];
    like->hCursor = LoadCursorA(nullptr, reinterpret_cast<const char*>(IDC_ARROW));
    like->hbrBackground = HBRUSH(std::uint32_t(c[8]));
    like->hInstance = self();
    return std::uint32_t(c[2]) << 16 | c[1];
}

}

void Controls::setUp()
{
    WNDCLASSA kind = {};

    s_listBox = procedureOf("LISTBOX", &kind);
    kind.lpfnWndProc = &listProcedure;
    kind.lpszClassName = kList;
    RegisterClassA(&kind);
    kind = {};
    s_static = procedureOf("STATIC", &kind);
    kind.lpfnWndProc = &barProcedure;
    kind.lpszClassName = kBar;
    RegisterClassA(&kind);
}

bool Controls::heard(UINT message, std::uint32_t w, std::uint32_t l, std::uint32_t* answer)
{
    int column = 0;
    const HWND from = HWND(l & 0xffff);

    *answer = 0;

    if (message == WM_COMMAND)
    {
        if (List* list = List::ofHead(from, &column))
        {
            if (l >> 16 == BN_CLICKED) list->clicked(column);
            return true;
        }

        List* list = List::of(from);

        if (list && l >> 16 == LBN_SELCHANGE)
        {
            list->chosen();
        }

        if (list && l >> 16 == LBN_DBLCLK)
        {
            list->notify(NM_DBLCLK, list->row, 0, 0);
        }

        return list != nullptr;
    }

    if (message == WM_VKEYTOITEM)
    {
        List* list = List::of(from);

        if (list)
        {
            list->key(int(w));
            *answer = ~0u; // and what the key does in every list box
        }

        return list != nullptr;
    }

    if (message == WM_DRAWITEM || message == WM_MEASUREITEM)
    {
        auto* item = static_cast<std::uint8_t*>(Near::flat(l));
        auto* v = reinterpret_cast<std::uint16_t*>(item);

        if (message == WM_MEASUREITEM)
        {
            for (const List& each : s_lists)
            {
                if (v[0] == ODT_LISTBOX && each.high) v[4] = std::uint16_t(each.high);
            }

            *answer = 1;
            return v[0] == ODT_LISTBOX;
        }

        List* list = List::of(HWND(std::uint32_t(v[5])));

        if (list)
        {
            list->draw(item);
            *answer = 1;
        }

        return list != nullptr;
    }

    return false;
}

bool Controls::place(HWND window, RECT* to)
{
    const List* list = List::of(window);

    if (!list || !list->parent)
    {
        return false;
    }

    *to = list->whole;
    MapWindowPoints(list->parent, nullptr, reinterpret_cast<POINT*>(to), 2);
    return true;
}

bool Controls::put(HWND window, int x, int y, int width, int height)
{
    List* list = List::of(window);

    if (!list || !list->parent)
    {
        return false;
    }

    list->whole = { x, y, x + width, y + height };
    list->arrange();
    return true;
}

void Controls::shown(HWND window, bool is)
{
    if (List* list = List::of(window))
    {
        list->show(is);
    }
}

bool Controls::style(HWND window, LONG* to)
{
    const List* list = List::of(window);

    if (list)
    {
        *to = list->style;
    }

    return list != nullptr;
}

bool Controls::setStyle(HWND window, LONG style)
{
    List* list = List::of(window);

    if (list && ((list->style ^ style) & LVS_TYPEMASK))
    {
        list->remake(style);
    }

    return list != nullptr;
}

} // namespace updraft::win16

using namespace updraft::win16;

extern "C"
{

static void WINAPI near_InitCommonControls() {}

static HIMAGELIST WINAPI near_ImageList_Create(int width, int, UINT, int, int)
{
    auto* p = static_cast<Pictures*>(malloc(sizeof(Pictures)));
    if (p) { p->side = width; p->count = 0; }
    return reinterpret_cast<HIMAGELIST>(p);
}

static int WINAPI near_ImageList_Add(HIMAGELIST list, HBITMAP picture, HBITMAP)
{
    auto* p = reinterpret_cast<Pictures*>(list);
    if (p->count == int(sizeof p->all / sizeof *p->all)) return -1;
    if (p->side < 32) return p->count++; // no list box shows small ones beside its words
    const HDC screen = GetDC(nullptr), a = CreateCompatibleDC(screen), b = CreateCompatibleDC(screen);
    const HBITMAP own = CreateCompatibleBitmap(screen, p->side, p->side);
    const HGDIOBJ x = SelectObject(a, picture), y = SelectObject(b, own);
    BitBlt(b, 0, 0, p->side, p->side, a, 0, 0, SRCCOPY);
    SelectObject(a, x);
    SelectObject(b, y);
    DeleteDC(a);
    DeleteDC(b);
    ReleaseDC(nullptr, screen);
    p->all[p->count] = own;
    return p->count++;
}

static int WINAPI near_ImageList_GetImageCount(HIMAGELIST list) { return reinterpret_cast<Pictures*>(list)->count; }

}

namespace updraft::win16
{

#define OF(NAME) { #NAME, reinterpret_cast<const void*>(&near_##NAME) }

static const Export s_controls[] = { OF(ImageList_Add), OF(ImageList_Create), OF(ImageList_GetImageCount), OF(InitCommonControls) };

const Exports kControls = { "COMCTL32", s_controls, sizeof s_controls / sizeof *s_controls };

} // namespace updraft::win16
