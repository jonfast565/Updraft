#include "Controls.h"

#include "Bar.h"
#include "commctrl.h"
#include "ControlParts.h"
#include "List.h"
#include "Pictures.h"

#include <cstdlib>
#include <cstring>

extern "C" void* malloc(std::size_t);

namespace updraft::win16
{

namespace
{

constexpr int kStyleAt = 18; // in 3.1's CREATESTRUCT, whose handles and numbers have two bytes
constexpr const char* kBar = "msctls_progress32";
std::uint32_t s_static = 0;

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
        const LONG own =
            LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_WANTKEYBOARDINPUT |
            (icons ? LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_MULTICOLUMN | WS_HSCROLL : LBS_USETABSTOPS | WS_VSCROLL);

        List::open(window, style);
        setStyleOf(window, l, (style & LONG(0xffff0000) & ~(WS_HSCROLL | WS_VSCROLL)) | own);
    }

    const LRESULT out = list && message >= LVM_FIRST && message < LVM_FIRST + 0x100 ? list->asked(message, w, l)
                        : list && message == WM_SETREDRAW
                            ? (list->redraw(w != 0), 0)
                            : ControlParts::original(ControlParts::s_listBox, window, message, w, l);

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
            bar->done = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_BLACKRECT, 0, 0, 0, 0, window,
                                        HMENU(1), ControlParts::self(), nullptr);
        }

        if (to != bar->at || to == 0)
        {
            const bool shorter = to < bar->at;

            bar->at = to > 100 ? 100 : to;
            MoveWindow(bar->done, 2, 2, int(all.right - 4) * bar->at / 100, int(all.bottom) - 4, TRUE);

            if (shorter)
            {
                // a frame of 3.1 leaves what is inside it to the window below
                MapWindowPoints(window, GetParent(window), reinterpret_cast<POINT*>(&all), 2);
                InvalidateRect(GetParent(window), &all, TRUE);
                UpdateWindow(GetParent(window));
            }

            UpdateWindow(window);
        }

        return 0;
    }

    if (message == WM_DESTROY && bar)
    {
        bar->window = nullptr;
    }

    return message >= WM_USER ? 0 : ControlParts::original(s_static, window, message, w, l);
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
    like->hInstance = ControlParts::self();
    return std::uint32_t(c[2]) << 16 | c[1];
}

}

void Controls::setUp()
{
    WNDCLASSA kind = {};

    ControlParts::s_listBox = procedureOf("LISTBOX", &kind);
    kind.lpfnWndProc = &listProcedure;
    kind.lpszClassName = ControlParts::kList;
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
            if (l >> 16 == BN_CLICKED)
            {
                list->clicked(column);
            }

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
            for (const List& each : ControlParts::s_lists)
            {
                if (v[0] == ODT_LISTBOX && each.high)
                {
                    v[4] = std::uint16_t(each.high);
                }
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
    void WINAPI InitCommonControls() {}

    HIMAGELIST WINAPI ImageList_Create(int width, int, UINT, int, int)
    {
        auto* p = static_cast<Pictures*>(malloc(sizeof(Pictures)));

        if (p)
        {
            p->side = width;
            p->count = 0;
        }

        return reinterpret_cast<HIMAGELIST>(p);
    }

    int WINAPI ImageList_Add(HIMAGELIST list, HBITMAP picture, HBITMAP)
    {
        auto* p = reinterpret_cast<Pictures*>(list);

        if (p->count == int(sizeof p->all / sizeof *p->all))
        {
            return -1;
        }

        if (p->side < 32)
        {
            return p->count++; // no list box shows small ones beside its words
        }

        const HDC screen = GetDC(nullptr);
        const HDC a = CreateCompatibleDC(screen);
        const HDC b = CreateCompatibleDC(screen);
        const HBITMAP own = CreateCompatibleBitmap(screen, p->side, p->side);
        const HGDIOBJ x = SelectObject(a, picture);
        const HGDIOBJ y = SelectObject(b, own);

        BitBlt(b, 0, 0, p->side, p->side, a, 0, 0, SRCCOPY);
        SelectObject(a, x);
        SelectObject(b, y);
        DeleteDC(a);
        DeleteDC(b);
        ReleaseDC(nullptr, screen);
        p->all[p->count] = own;
        return p->count++;
    }

    int WINAPI ImageList_GetImageCount(HIMAGELIST list)
    {
        return reinterpret_cast<Pictures*>(list)->count;
    }
}

namespace updraft::win16
{

#define OF(NAME) { #NAME, reinterpret_cast<const void*>(&NAME) }

static const Export s_controls[] =
{
    OF(ImageList_Add), OF(ImageList_Create), OF(ImageList_GetImageCount), OF(InitCommonControls)
};

const Exports kControls =
{
    "COMCTL32",
    s_controls,
    sizeof s_controls / sizeof *s_controls
};

} // namespace updraft::win16
