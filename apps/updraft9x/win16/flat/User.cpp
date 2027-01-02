// Windows and dialogs: Windows 3.1's own do all the work, and here is only what 32-bit programs say in another way.
#include "Controls.h"
#include "Holds.h"
#include "Kind.h"
#include "Now.h"
#include "Owner.h"
#include "Point16.h"
#include "Rect16.h"
#include "Said.h"

#include <windows.h>
#include <cstring>
#include <ddeml.h>

namespace updraft::win16
{

namespace
{

struct __attribute__((packed)) Message16
{
    std::uint16_t window;
    std::uint16_t message;
    std::uint16_t w;
    std::uint32_t l;
    std::uint32_t time;
    Point16 at;
};

struct __attribute__((packed)) Class16
{
    std::uint16_t style;
    std::uint32_t procedure;
    std::uint16_t more;
    std::uint16_t moreWindow;
    std::uint16_t instance;
    std::uint16_t icon;
    std::uint16_t cursor;
    std::uint16_t brush;
    std::uint32_t menu;
    std::uint32_t name;
};

struct __attribute__((packed)) Paint16
{
    std::uint16_t dc;
    std::uint16_t erase;
    Rect16 at;
    std::uint16_t restore;
    std::uint16_t update;
    std::uint8_t reserved[16];
};

static_assert(sizeof(Message16) == 18 && sizeof(Class16) == 26 && sizeof(Paint16) == 32);
Now* s_now = nullptr;
Kind s_kinds[16];
Owner s_owners[96];
DLGPROC s_opening = nullptr;
WNDENUMPROC s_each = nullptr;
constexpr UINT kColour16 = 0x19;
constexpr UINT kGone = 0x82;

std::uint32_t n(const void* handle)
{
    return reinterpret_cast<std::uint32_t>(handle);
}

// A 32-bit program takes the place where it lies in memory for its instance.
Arg own(HINSTANCE i)
{
    return W(n(i) < 0x10000 ? n(i) : std::uint32_t(Near::boot().instance));
}

HWND window(std::uint32_t r)
{
    return HWND(r & 0xffff);
}

int number(std::uint32_t r)
{
    return std::int16_t(r & 0xffff);
}

bool yes(std::uint32_t r)
{
    return (r & 0xffff) != 0;
}

Rect16 small(const RECT& r)
{
    return { std::int16_t(r.left), std::int16_t(r.top), std::int16_t(r.right), std::int16_t(r.bottom) };
}

RECT big(const Rect16& r)
{
    return { r.left, r.top, r.right, r.bottom };
}

Owner* owner(std::uint32_t window, bool make)
{
    Owner* empty = nullptr;

    for (Owner& o : s_owners)
    {
        if (o.window == window)
        {
            return &o;
        }

        if (!o.window && !empty)
        {
            empty = &o;
        }
    }

    if (!make || !empty)
    {
        return nullptr;
    }

    *empty = { window, nullptr, nullptr };

    return empty;
}

WNDPROC ofClass(HWND window)
{
    char name[40] = "";

    GetClassNameA(window, name, sizeof name);

    for (const Kind& k : s_kinds)
    {
        if (k.procedure && lstrcmpiA(k.name, name) == 0)
        {
            return k.procedure;
        }
    }

    return nullptr;
}

// What Windows says, in the 32-bit way.
Said heard(UINT message, std::uint32_t w, std::uint32_t l)
{
    const std::uint32_t low = l & 0xffff;
    const std::uint32_t high = l >> 16;
    switch (message)
    {
    case WM_COMMAND:
    case WM_ACTIVATE:
        return message == WM_COMMAND ? Said{ message, w | high << 16, LPARAM(low) }
                                     : Said{ message, w | high << 16, LPARAM(low) };
    case WM_HSCROLL:
    case WM_VSCROLL:
        return { message, w | low << 16, LPARAM(high) };
    case WM_MENUSELECT:
        return { message, w | low << 16, LPARAM(high) };
    case kColour16:
        return { WM_CTLCOLORMSGBOX + high, w, LPARAM(low) };
    default:
        return { message, w, LPARAM(l) };
    }
}

// The same the other way. The controls' own messages begin at WM_USER there.
Said told(const Said& s, Holds& holds)
{
    const UINT m = s.message;
    const std::uint32_t high = s.w >> 16;
    const std::uint32_t low = s.w & 0xffff;
    const auto l = std::uint32_t(s.l);

    holds = Holds::Number;

    switch (m)
    {
    case WM_COMMAND:
    case WM_ACTIVATE:
        return { m, low, LPARAM(MAKELONG(l, high)) };
    case WM_HSCROLL:
    case WM_VSCROLL:
    case WM_MENUSELECT:
        return { m, low, LPARAM(MAKELONG(high, l)) };
    case WM_SETTEXT:
    case WM_GETTEXT:
        holds = Holds::Text;
        return s;
    case EM_SETSEL:
        return { WM_USER + 1, 0, LPARAM(MAKELONG(s.w, l)) };
    case EM_LINESCROLL:
        return { WM_USER + 6, 0, LPARAM(MAKELONG(l, s.w)) };
    default:
        break;
    }

    if (m >= WM_CTLCOLORMSGBOX && m <= WM_CTLCOLORSTATIC)
    {
        return { kColour16, s.w, LPARAM(MAKELONG(l, m - WM_CTLCOLORMSGBOX)) };
    }

    if (m >= EM_GETSEL && m <= EM_GETPASSWORDCHAR)
    {
        const UINT i = m - EM_GETSEL;

        holds = m == EM_REPLACESEL || m == EM_GETLINE ? Holds::Text
                : i >= 2 && i <= 4                    ? Holds::Rect
                : m == EM_SETTABSTOPS                 ? Holds::Numbers
                                                      : Holds::Number;
        return { WM_USER + i, s.w, s.l };
    }

    if (m >= BM_GETCHECK && m <= BM_SETSTYLE)
    {
        return { WM_USER + m - BM_GETCHECK, s.w, s.l };
    }

    if (m >= CB_GETEDITSEL && m <= CB_FINDSTRINGEXACT)
    {
        const bool text = m == CB_ADDSTRING || m == CB_DIR || m == CB_GETLBTEXT || m == CB_INSERTSTRING ||
                          m == CB_FINDSTRING || m == CB_SELECTSTRING || m == CB_FINDSTRINGEXACT;

        holds = text ? Holds::Text : Holds::Number;
        return { WM_USER + m - CB_GETEDITSEL, s.w, s.l };
    }

    if (m > CB_FINDSTRINGEXACT && m < LB_ADDSTRING)
    {
        return m == STM_SETICON || m == STM_GETICON ? Said{ WM_USER + m - STM_SETICON, s.w, s.l }
                                                    : Said{ WM_NULL, 0, 0 };
    }

    if (m >= LB_ADDSTRING && m <= LB_FINDSTRINGEXACT)
    {
        const bool text = m == LB_ADDSTRING || m == LB_INSERTSTRING || m == LB_GETTEXT || m == LB_SELECTSTRING ||
                          m == LB_DIR || m == LB_FINDSTRING || m == LB_FINDSTRINGEXACT;

        holds = text                  ? Holds::Text
                : m == LB_GETITEMRECT ? Holds::Rect
                : m == LB_SETTABSTOPS ? Holds::Numbers
                                      : Holds::Number;
        return { WM_USER + m - LB_ADDSTRING + 1, s.w, s.l };
    }

    return s;
}

// To a function of Windows that takes a window and a message.
LRESULT pass(const Function& f, HWND window, const Said& what)
{
    Holds holds;
    const Said s = told(what, holds);

    if (holds == Holds::Text)
    {
        return LRESULT(f(W(window), W(s.message), W(s.w > 0xfff0 && s.message == WM_GETTEXT ? 0xfff0 : s.w),
                         P(reinterpret_cast<void*>(s.l))));
    }

    if (holds == Holds::Rect)
    {
        auto* at = reinterpret_cast<RECT*>(s.l);
        Rect16 r = at ? small(*at) : Rect16{};
        const LRESULT out = f(W(window), W(s.message), W(s.w), P(at ? &r : nullptr));

        if (at)
        {
            *at = big(r);
        }

        return out;
    }

    if (holds == Holds::Numbers)
    {
        std::int16_t all[32];
        const auto* from = reinterpret_cast<const int*>(s.l);
        const std::uint32_t count = s.w < 32 ? s.w : 32;

        for (std::uint32_t i = 0; i < count && from; ++i)
        {
            all[i] = std::int16_t(from[i]);
        }

        return LRESULT(f(W(window), W(s.message), W(count), P(from ? all : nullptr)));
    }

    return LRESULT(f(W(window), W(s.message), W(s.w), L(std::uint32_t(s.l))));
}

// What a procedure leaves to Windows goes back as it came.
LRESULT leftToWindows(const Function& f, HWND window, UINT message, WPARAM w, LPARAM l)
{
    const Now* now = s_now;
    if (now && now->window == window && now->big.message == message && now->big.w == w && now->big.l == l)
    {
        return LRESULT(f(W(window), W(std::uint32_t(now->message)), W(std::uint32_t(now->w)), L(now->l)));
    }

    return pass(f, window, { message, w, l });
}

std::uint32_t arrived(bool dialog, std::uint32_t at, std::uint32_t message, std::uint32_t w, std::uint32_t l)
{
    Near::trace(dialog ? "  > dialog, message" : "  > window, message", at << 16 | message);

    if (std::uint32_t answer; Controls::heard(message, w, l, &answer))
    {
        return answer;
    }

    Owner* o = owner(at, true);

    Now now =
    {
        HWND(at),
        heard(message, w, l),
        std::uint16_t(message),
        std::uint16_t(w),
        l,
        s_now
    };

    if (!o)
    {
        return dialog ? 0 : U16("DEFWINDOWPROC")(W(at), W(message), W(w), L(l));
    }

    if (dialog && !o->dialog)
    {
        o->dialog = s_opening;
    }

    if (!dialog && !o->window32)
    {
        o->window32 = ofClass(HWND(at));
    }

    const auto dialog32 = o->dialog;
    const auto window32 = o->window32;
    std::uint32_t out = 0;

    s_now = &now;

    if (dialog)
    {
        out = dialog32 ? std::uint32_t(dialog32(HWND(at), now.big.message, now.big.w, now.big.l)) : 0;
        out = out && !(out & 0xffff) ? 1 : out;
    }
    else
    {
        out = std::uint32_t(window32 ? window32(HWND(at), now.big.message, now.big.w, now.big.l)
                                     : DefWindowProcA(HWND(at), now.big.message, now.big.w, now.big.l));
    }

    s_now = now.outer;
    Near::trace("  <", out);

    if (message == kGone)
    {
        if (Owner* gone = owner(at, false); gone && (!dialog || !gone->window32))
        {
            gone->window = 0;
        }
    }

    return out;
}

void toBig(MSG* to, const Message16& from)
{
    const Said s = heard(from.message, from.w, from.l);
    *to =
    {
        HWND(std::uint32_t(from.window)),
        s.message,
        s.w,
        s.l,
        from.time,
        {
            from.at.x,
            from.at.y
        }
    };
}

Message16 toSmall(const MSG* from)
{
    Holds holds;
    const Said s = told({ from->message, from->wParam, from->lParam }, holds);
    return
    {
        std::uint16_t(n(from->hwnd)),
        std::uint16_t(s.message),
        std::uint16_t(s.w),
        std::uint32_t(s.l),
        from->time,
        { std::int16_t(from->pt.x), std::int16_t(from->pt.y) }
    };
}

int openDialog(bool modal, HINSTANCE instance, LPCSTR name, HWND parent, DLGPROC procedure, LPARAM l)
{
    const DLGPROC before = s_opening;
    const std::uint32_t door = procedure ? Near::boot().dialog : 0;

    s_opening = procedure;

    const auto& f = modal ? U16("DIALOGBOXPARAM") : U16("CREATEDIALOGPARAM");
    const std::uint32_t out = f(own(instance), P(name), W(parent), L(door), L(std::uint32_t(l)));

    Near::trace("  dialog", out);

    s_opening = before;
    return number(out);
}

}

std::uint32_t fromWindows(std::uint32_t kind, std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d)
{
    if (kind == 3)
    {
        return s_each ? std::uint32_t(s_each(HWND(a), LPARAM(d))) : 0;
    }

    return arrived(kind == 2, a, b, c, d);
}

} // namespace updraft::win16

using namespace updraft::win16;
extern "C"
{
    ATOM WINAPI RegisterClassA(const WNDCLASSA* k)
    {
        Class16 c =
        {
            std::uint16_t(k->style), Near::boot().window, std::uint16_t(k->cbClsExtra), std::uint16_t(k->cbWndExtra),
            std::uint16_t(own(k->hInstance).value), std::uint16_t(n(k->hIcon)), std::uint16_t(n(k->hCursor)),
            std::uint16_t(n(k->hbrBackground)),
            n(k->lpszMenuName) < 0x10000 ? n(k->lpszMenuName) : Near::through(k->lpszMenuName, 8),
            Near::through(k->lpszClassName, 9)
        };

        const ATOM out = ATOM(U16("REGISTERCLASS")(P(&c)));

        Near::trace("  class", out);

        for (Kind& e : s_kinds)
        {
            if (out && !e.procedure)
            {
                lstrcpynA(e.name, k->lpszClassName, sizeof e.name);
                e.procedure = k->lpfnWndProc;
                break;
            }
        }

        return out;
    }

    HWND WINAPI CreateWindowExA(DWORD more, LPCSTR kind, LPCSTR title, DWORD style, int x, int y, int w, int h,
                                HWND parent, HMENU menu, HINSTANCE instance, LPVOID data)
    {
        const auto at = [](int v)
        {
            return W(v == int(CW_USEDEFAULT) ? 0x8000u : unsigned(v));
        };

        return window(U16("CREATEWINDOWEX")(L(more), P(kind), P(title ? title : ""), L(style), at(x), at(y), at(w),
                                            at(h), W(parent), W(menu), own(instance), L(n(data))));
    }

    BOOL WINAPI DestroyWindow(HWND w)
    {
        return yes(U16("DESTROYWINDOW")(W(w)));
    }

    HWND WINAPI CreateDialogParamA(HINSTANCE i, LPCSTR name, HWND parent, DLGPROC p, LPARAM l)
    {
        return window(std::uint32_t(openDialog(false, i, name, parent, p, l)));
    }

    INT_PTR WINAPI DialogBoxParamA(HINSTANCE i, LPCSTR name, HWND parent, DLGPROC p, LPARAM l)
    {
        return openDialog(true, i, name, parent, p, l);
    }

    BOOL WINAPI EndDialog(HWND w, INT_PTR r)
    {
        U16("ENDDIALOG")(W(w), W(unsigned(r)));
        return TRUE;
    }

    LRESULT WINAPI DefWindowProcA(HWND h, UINT m, WPARAM w, LPARAM l)
    {
        return leftToWindows(U16("DEFWINDOWPROC"), h, m, w, l);
    }

    LRESULT WINAPI DefDlgProcA(HWND h, UINT m, WPARAM w, LPARAM l)
    {
        return leftToWindows(U16("DEFDLGPROC"), h, m, w, l);
    }

    LRESULT WINAPI SendMessageA(HWND h, UINT m, WPARAM w, LPARAM l)
    {
        const LRESULT out = pass(U16("SENDMESSAGE"), h, { m, w, l });

        return m == WM_GETFONT ? out & 0xffff : out;
    }

    LRESULT WINAPI SendDlgItemMessageA(HWND h, int id, UINT m, WPARAM w, LPARAM l)
    {
        return SendMessageA(GetDlgItem(h, id), m, w, l);
    }

    BOOL WINAPI PostMessageA(HWND h, UINT m, WPARAM w, LPARAM l)
    {
        return yes(std::uint32_t(pass(U16("POSTMESSAGE"), h, { m, w, l })));
    }

    void WINAPI PostQuitMessage(int code)
    {
        U16("POSTQUITMESSAGE")(W(unsigned(code)));
    }

    BOOL WINAPI GetMessageA(LPMSG to, HWND h, UINT first, UINT last)
    {
        Message16 m = {};
        const BOOL out = yes(U16("GETMESSAGE")(P(&m), W(h), W(first), W(last)));

        toBig(to, m);
        return out;
    }

    BOOL WINAPI PeekMessageA(LPMSG to, HWND h, UINT first, UINT last, UINT how)
    {
        Message16 m = {};
        const BOOL out = yes(U16("PEEKMESSAGE")(P(&m), W(h), W(first), W(last), W(how)));

        toBig(to, m);
        return out;
    }

    BOOL WINAPI TranslateMessage(const MSG* from)
    {
        Message16 m = toSmall(from);

        return yes(U16("TRANSLATEMESSAGE")(P(&m)));
    }

    LRESULT WINAPI DispatchMessageA(const MSG* from)
    {
        Message16 m = toSmall(from);

        return LRESULT(U16("DISPATCHMESSAGE")(P(&m)));
    }

    BOOL WINAPI IsDialogMessageA(HWND h, LPMSG from)
    {
        Message16 m = toSmall(from);

        return yes(U16("ISDIALOGMESSAGE")(W(h), P(&m)));
    }

    int WINAPI TranslateAcceleratorA(HWND h, HACCEL a, LPMSG from)
    {
        Message16 m = toSmall(from);

        return number(U16("TRANSLATEACCELERATOR")(W(h), W(a), P(&m)));
    }

    DWORD WINAPI GetMessagePos()
    {
        return U16("GETMESSAGEPOS")();
    }

    UINT WINAPI RegisterWindowMessageA(LPCSTR name)
    {
        return U16("REGISTERWINDOWMESSAGE")(P(name)) & 0xffff;
    }

    LONG WINAPI GetWindowLongA(HWND h, int i)
    {
        if (i == GWL_WNDPROC)
        {
            const Owner* o = owner(n(h), false);

            return LONG(o ? o->window32 : nullptr);
        }

        if (i == GWL_ID || i == GWL_HINSTANCE || i == GWL_HWNDPARENT)
        {
            return number(U16("GETWINDOWWORD")(W(h), W(unsigned(i))));
        }

        if (LONG style = 0; i == GWL_STYLE && Controls::style(h, &style))
        {
            return style;
        }

        return LONG(U16("GETWINDOWLONG")(W(h), W(unsigned(i))));
    }

    LONG WINAPI SetWindowLongA(HWND h, int i, LONG v)
    {
        if (i == GWL_WNDPROC)
        {
            return 0; // nobody takes over another's window here
        }

        if (i == GWL_ID || i == GWL_HINSTANCE || i == GWL_HWNDPARENT)
        {
            return number(U16("SETWINDOWWORD")(W(h), W(unsigned(i)), W(unsigned(v))));
        }

        if (i == GWL_STYLE && Controls::setStyle(h, v))
        {
            return v;
        }

        return LONG(U16("SETWINDOWLONG")(W(h), W(unsigned(i)), L(std::uint32_t(v))));
    }

    BOOL WINAPI GetWindowRect(HWND h, LPRECT to)
    {
        if (Controls::place(h, to))
        {
            return TRUE;
        }

        Rect16 r = {};

        U16("GETWINDOWRECT")(W(h), P(&r));

        *to = big(r);

        return TRUE;
    }

    BOOL WINAPI GetClientRect(HWND h, LPRECT to)
    {
        Rect16 r = {};

        U16("GETCLIENTRECT")(W(h), P(&r));

        *to = big(r);

        return TRUE;
    }

    BOOL WINAPI MapDialogRect(HWND h, LPRECT at)
    {
        Rect16 r = small(*at);

        U16("MAPDIALOGRECT")(W(h), P(&r));

        *at = big(r);

        return TRUE;
    }

    BOOL WINAPI InvalidateRect(HWND h, const RECT* at, BOOL erase)
    {
        Rect16 r = at ? small(*at) : Rect16{};

        U16("INVALIDATERECT")(W(h), P(at ? &r : nullptr), W(unsigned(erase)));
        return TRUE;
    }

    BOOL WINAPI RedrawWindow(HWND h, const RECT* at, HRGN region, UINT how)
    {
        Rect16 r = at ? small(*at) : Rect16{};

        return yes(U16("REDRAWWINDOW")(W(h), P(at ? &r : nullptr), W(region), W(how)));
    }

    int WINAPI FillRect(HDC dc, const RECT* at, HBRUSH b)
    {
        Rect16 r = small(*at);

        return number(U16("FILLRECT")(W(dc), P(&r), W(b)));
    }

    BOOL WINAPI EqualRect(const RECT* a, const RECT* b)
    {
        return !std::memcmp(a, b, sizeof *a);
    }

    int WINAPI DrawTextA(HDC dc, LPCSTR s, int count, LPRECT at, UINT how)
    {
        Rect16 r = small(*at);
        const int out = number(U16("DRAWTEXT")(W(dc), P(s), W(unsigned(count)), P(&r), W(how & 0xfff)));
        *at = big(r);

        return out;
    }

    static BOOL s_point(const Function& f, HWND h, LPPOINT at)
    {
        Point16 p =
        {
            std::int16_t(at->x),
            std::int16_t(at->y)
        };

        f(W(h), P(&p));

        *at = { p.x, p.y };

        return TRUE;
    }

    BOOL WINAPI ScreenToClient(HWND h, LPPOINT at)
    {
        return s_point(U16("SCREENTOCLIENT"), h, at);
    }

    BOOL WINAPI ClientToScreen(HWND h, LPPOINT at)
    {
        return s_point(U16("CLIENTTOSCREEN"), h, at);
    }

    BOOL WINAPI GetCursorPos(LPPOINT to)
    {
        Point16 p = {};

        U16("GETCURSORPOS")(P(&p));

        *to = { p.x, p.y };

        return TRUE;
    }

    int WINAPI MapWindowPoints(HWND from, HWND to, LPPOINT at, UINT count)
    {
        for (UINT i = 0; i < count; ++i)
        {
            Point16 p =
            {
                std::int16_t(at[i].x),
                std::int16_t(at[i].y)
            };

            U16("MAPWINDOWPOINTS")(W(from), W(to), P(&p), W(1u));
            at[i] = { p.x, p.y };
        }

        return 1;
    }

    HDC WINAPI BeginPaint(HWND h, LPPAINTSTRUCT to)
    {
        Paint16 p = {};
        const HDC out = HDC(U16("BEGINPAINT")(W(h), P(&p)) & 0xffff);

        std::memset(to, 0, sizeof *to);
        to->hdc = out;
        to->fErase = p.erase;
        to->rcPaint = big(p.at);
        std::memcpy(to->rgbReserved, &p, sizeof p);
        return out;
    }

    BOOL WINAPI EndPaint(HWND h, const PAINTSTRUCT* from)
    {
        Paint16 p;

        std::memcpy(&p, from->rgbReserved, sizeof p);
        U16("ENDPAINT")(W(h), P(&p));
        return TRUE;
    }

    HDC WINAPI GetDC(HWND h)
    {
        return HDC(U16("GETDC")(W(h)) & 0xffff);
    }

    int WINAPI ReleaseDC(HWND h, HDC dc)
    {
        return number(U16("RELEASEDC")(W(h), W(dc)));
    }

    BOOL WINAPI DrawIcon(HDC dc, int x, int y, HICON i)
    {
        return yes(U16("DRAWICON")(W(dc), W(unsigned(x)), W(unsigned(y)), W(i)));
    }

    DWORD WINAPI GetSysColor(int i)
    {
        return U16("GETSYSCOLOR")(W(unsigned(i)));
    }

    int WINAPI GetSystemMetrics(int i)
    {
        return i < 45 ? number(U16("GETSYSTEMMETRICS")(W(unsigned(i)))) : 0;
    }

    BOOL WINAPI SetWindowPos(HWND h, HWND after, int x, int y, int w, int t, UINT how)
    {
        return yes(U16("SETWINDOWPOS")(W(h), W(after), W(unsigned(x)), W(unsigned(y)), W(unsigned(w)), W(unsigned(t)),
                                       W(how & 0x3ff)));
    }

    BOOL WINAPI MoveWindow(HWND h, int x, int y, int w, int t, BOOL paint)
    {
        return Controls::put(h, x, y, w, t) ||
               yes(U16("MOVEWINDOW")(W(h), W(unsigned(x)), W(unsigned(y)), W(unsigned(w)), W(unsigned(t)),
                                     W(unsigned(paint))));
    }

    BOOL WINAPI ShowWindow(HWND h, int how)
    {
        Controls::shown(h, how != SW_HIDE);
        return yes(U16("SHOWWINDOW")(W(h), W(unsigned(how))));
    }

    BOOL WINAPI UpdateWindow(HWND h)
    {
        U16("UPDATEWINDOW")(W(h));
        return TRUE;
    }

    BOOL WINAPI EnableWindow(HWND h, BOOL is)
    {
        return yes(U16("ENABLEWINDOW")(W(h), W(unsigned(is))));
    }

    BOOL WINAPI IsWindow(HWND h)
    {
        return yes(U16("ISWINDOW")(W(h)));
    }

    BOOL WINAPI IsIconic(HWND h)
    {
        return yes(U16("ISICONIC")(W(h)));
    }

    BOOL WINAPI IsWindowEnabled(HWND h)
    {
        return yes(U16("ISWINDOWENABLED")(W(h)));
    }

    BOOL WINAPI IsWindowVisible(HWND h)
    {
        return yes(U16("ISWINDOWVISIBLE")(W(h)));
    }

    HWND WINAPI SetFocus(HWND h)
    {
        return window(U16("SETFOCUS")(W(h)));
    }

    HWND WINAPI GetFocus()
    {
        return window(U16("GETFOCUS")());
    }

    HWND WINAPI SetCapture(HWND h)
    {
        return window(U16("SETCAPTURE")(W(h)));
    }

    HWND WINAPI GetCapture()
    {
        return window(U16("GETCAPTURE")());
    }

    BOOL WINAPI ReleaseCapture()
    {
        U16("RELEASECAPTURE")();
        return TRUE;
    }

    HWND WINAPI SetActiveWindow(HWND h)
    {
        return window(U16("SETACTIVEWINDOW")(W(h)));
    }

    BOOL WINAPI SetForegroundWindow(HWND h)
    {
        U16("BRINGWINDOWTOTOP")(W(h));
        U16("SETACTIVEWINDOW")(W(h));
        return TRUE;
    }

    HWND WINAPI GetForegroundWindow()
    {
        return window(U16("GETACTIVEWINDOW")());
    }

    HWND WINAPI GetLastActivePopup(HWND h)
    {
        return window(U16("GETLASTACTIVEPOPUP")(W(h)));
    }

    HWND WINAPI GetParent(HWND h)
    {
        return window(U16("GETPARENT")(W(h)));
    }

    HWND WINAPI GetWindow(HWND h, UINT which)
    {
        return window(U16("GETWINDOW")(W(h), W(which)));
    }

    HWND WINAPI FindWindowA(LPCSTR kind, LPCSTR title)
    {
        return window(U16("FINDWINDOW")(P(kind), P(title)));
    }

    DWORD WINAPI GetWindowThreadProcessId(HWND h, LPDWORD to)
    {
        const DWORD t = U16("GETWINDOWTASK")(W(h)) & 0xffff;

        if (to)
        {
            *to = t;
        }

        return t;
    }

    BOOL WINAPI EnumWindows(WNDENUMPROC f, LPARAM l)
    {
        const WNDENUMPROC before = s_each;

        s_each = f;

        const BOOL out = yes(U16("ENUMWINDOWS")(L(Near::boot().each), L(std::uint32_t(l))));

        s_each = before;
        return out;
    }

    int WINAPI GetClassNameA(HWND h, LPSTR to, int size)
    {
        return number(U16("GETCLASSNAME")(W(h), P(to), W(unsigned(size))));
    }

    int WINAPI GetWindowTextA(HWND h, LPSTR to, int size)
    {
        return number(U16("GETWINDOWTEXT")(W(h), P(to), W(unsigned(size))));
    }

    BOOL WINAPI SetWindowTextA(HWND h, LPCSTR s)
    {
        U16("SETWINDOWTEXT")(W(h), P(s));
        return TRUE;
    }

    HWND WINAPI GetDlgItem(HWND h, int id)
    {
        return window(U16("GETDLGITEM")(W(h), W(unsigned(id))));
    }

    UINT WINAPI GetDlgItemTextA(HWND h, int id, LPSTR to, int size)
    {
        return UINT(number(U16("GETDLGITEMTEXT")(W(h), W(unsigned(id)), P(to), W(unsigned(size)))));
    }

    BOOL WINAPI SetDlgItemTextA(HWND h, int id, LPCSTR s)
    {
        U16("SETDLGITEMTEXT")(W(h), W(unsigned(id)), P(s));
        return TRUE;
    }

    BOOL WINAPI CheckRadioButton(HWND h, int first, int last, int one)
    {
        U16("CHECKRADIOBUTTON")(W(h), W(unsigned(first)), W(unsigned(last)), W(unsigned(one)));
        return TRUE;
    }

    int WINAPI MessageBoxA(HWND h, LPCSTR text, LPCSTR title, UINT how)
    {
        return number(U16("MESSAGEBOX")(W(h), P(text), P(title), W(how & 0x3fff)));
    }

    BOOL WINAPI WinHelpA(HWND h, LPCSTR file, UINT what, ULONG_PTR about)
    {
        const Arg with = what == HELP_KEY ? P(reinterpret_cast<const void*>(about)) : L(about);

        return yes(U16("WINHELP")(W(h), P(file), W(what), with));
    }

    // It has one thing for it: the computer starts again, whatever was asked.
    BOOL WINAPI ExitWindowsEx(UINT, DWORD)
    {
        constexpr DWORD kReboot = 0x43; // EW_REBOOTSYSTEM

        return yes(U16("EXITWINDOWS")(L(kReboot), W(0u)));
    }

    BOOL WINAPI MessageBeep(UINT how)
    {
        U16("MESSAGEBEEP")(W(how));
        return TRUE;
    }

    UINT_PTR WINAPI SetTimer(HWND h, UINT_PTR id, UINT ms, TIMERPROC)
    {
        return U16("SETTIMER")(W(h), W(id), W(ms > 0xffff ? 0xffff : ms), L(0)) & 0xffff;
    }

    BOOL WINAPI KillTimer(HWND h, UINT_PTR id)
    {
        return yes(U16("KILLTIMER")(W(h), W(id)));
    }

    HICON WINAPI LoadIconA(HINSTANCE i, LPCSTR name)
    {
        return HICON(U16("LOADICON")(own(i), P(name)) & 0xffff);
    }

    HCURSOR WINAPI LoadCursorA(HINSTANCE i, LPCSTR name)
    {
        return HCURSOR(U16("LOADCURSOR")(own(i), P(name)) & 0xffff);
    }

    HBITMAP WINAPI LoadBitmapA(HINSTANCE i, LPCSTR name)
    {
        return HBITMAP(U16("LOADBITMAP")(own(i), P(name)) & 0xffff);
    }

    HMENU WINAPI LoadMenuA(HINSTANCE i, LPCSTR name)
    {
        return HMENU(U16("LOADMENU")(own(i), P(name)) & 0xffff);
    }

    HACCEL WINAPI LoadAcceleratorsA(HINSTANCE i, LPCSTR name)
    {
        return HACCEL(U16("LOADACCELERATORS")(own(i), P(name)) & 0xffff);
    }

    HCURSOR WINAPI SetCursor(HCURSOR c)
    {
        return HCURSOR(U16("SETCURSOR")(W(c)) & 0xffff);
    }

    HMENU WINAPI GetMenu(HWND h)
    {
        return HMENU(U16("GETMENU")(W(h)) & 0xffff);
    }

    HMENU WINAPI GetSubMenu(HMENU m, int i)
    {
        return HMENU(U16("GETSUBMENU")(W(m), W(unsigned(i))) & 0xffff);
    }

    int WINAPI GetMenuItemCount(HMENU m)
    {
        return number(U16("GETMENUITEMCOUNT")(W(m)));
    }

    BOOL WINAPI AppendMenuA(HMENU m, UINT how, UINT_PTR id, LPCSTR text)
    {
        return yes(U16("APPENDMENU")(W(m), W(how), W(id), P(text)));
    }

    BOOL WINAPI DeleteMenu(HMENU m, UINT i, UINT how)
    {
        return yes(U16("DELETEMENU")(W(m), W(i), W(how)));
    }

    DWORD WINAPI CheckMenuItem(HMENU m, UINT i, UINT how)
    {
        return DWORD(number(U16("CHECKMENUITEM")(W(m), W(i), W(how))));
    }

    BOOL WINAPI EnableMenuItem(HMENU m, UINT i, UINT how)
    {
        return number(U16("ENABLEMENUITEM")(W(m), W(i), W(how)));
    }

    BOOL WINAPI TrackPopupMenu(HMENU m, UINT how, int x, int y, int, HWND h, const RECT*)
    {
        return yes(U16("TRACKPOPUPMENU")(W(m), W(how & 0x0e), W(unsigned(x)), W(unsigned(y)), W(0u), W(h), L(0)));
    }

    BOOL WINAPI OpenClipboard(HWND h)
    {
        return yes(U16("OPENCLIPBOARD")(W(h)));
    }

    BOOL WINAPI CloseClipboard()
    {
        return yes(U16("CLOSECLIPBOARD")());
    }

    BOOL WINAPI EmptyClipboard()
    {
        return yes(U16("EMPTYCLIPBOARD")());
    }

    HANDLE WINAPI SetClipboardData(UINT kind, HANDLE h)
    {
        return HANDLE(U16("SETCLIPBOARDDATA")(W(kind), W(h)) & 0xffff);
    }

    SHORT WINAPI GetKeyState(int k)
    {
        return SHORT(U16("GETKEYSTATE")(W(unsigned(k))));
    }

    BOOL WINAPI IsCharAlphaA(CHAR c)
    {
        return yes(U16("ISCHARALPHA")(W(unsigned(static_cast<unsigned char>(c)))));
    }

    SHORT WINAPI VkKeyScanA(CHAR c)
    {
        return SHORT(NEAR16("KEYBOARD", "VKKEYSCAN")(W(unsigned(static_cast<unsigned char>(c)))));
    }

    UINT WINAPI MapVirtualKeyA(UINT k, UINT how)
    {
        return NEAR16("KEYBOARD", "MAPVIRTUALKEY")(W(k), W(how)) & 0xffff;
    }

    BOOL WINAPI OemToCharBuffA(LPCSTR from, LPSTR to, DWORD count)
    {
        for (DWORD done = 0; done < count; done += 0x8000)
        {
            NEAR16("KEYBOARD", "OEMTOANSIBUFF")(P(from + done), P(to + done),
                                                W(count - done < 0x8000 ? count - done : 0x8000));
        }

        return TRUE;
    }

    UINT WINAPI DdeInitializeA(LPDWORD to, PFNCALLBACK, DWORD how, DWORD)
    {
        return NEAR16("DDEML", "DDEINITIALIZE")(P(to), L(Near::boot().dde), L(how), L(0)) & 0xffff;
    }

    BOOL WINAPI DdeUninitialize(DWORD d)
    {
        return yes(NEAR16("DDEML", "DDEUNINITIALIZE")(L(d)));
    }

    HSZ WINAPI DdeCreateStringHandleA(DWORD d, LPCSTR s, int page)
    {
        return HSZ(NEAR16("DDEML", "DDECREATESTRINGHANDLE")(L(d), P(s), W(unsigned(page))));
    }

    BOOL WINAPI DdeFreeStringHandle(DWORD d, HSZ s)
    {
        return yes(NEAR16("DDEML", "DDEFREESTRINGHANDLE")(L(d), L(n(s))));
    }

    HCONV WINAPI DdeConnect(DWORD d, HSZ a, HSZ b, PCONVCONTEXT)
    {
        return HCONV(NEAR16("DDEML", "DDECONNECT")(L(d), L(n(a)), L(n(b)), L(0)));
    }

    BOOL WINAPI DdeDisconnect(HCONV c)
    {
        return yes(NEAR16("DDEML", "DDEDISCONNECT")(L(n(c))));
    }

    HDDEDATA WINAPI DdeClientTransaction(LPBYTE data, DWORD size, HCONV c, HSZ item, UINT format, UINT kind, DWORD time,
                                         LPDWORD result)
    {
        return HDDEDATA(NEAR16("DDEML", "DDECLIENTTRANSACTION")(P(data), L(size), L(n(c)), L(n(item)), W(format),
                                                                W(kind), L(time), P(result)));
    }
}

namespace updraft::win16
{

#define OF(NAME) { #NAME, reinterpret_cast<const void*>(&NAME) }
static const Export s_user[] =
{
    OF(AppendMenuA), OF(BeginPaint), OF(CheckMenuItem), OF(CheckRadioButton), OF(ClientToScreen), OF(CloseClipboard),
    OF(CreateDialogParamA), OF(CreateWindowExA), OF(DdeClientTransaction), OF(DdeConnect), OF(DdeCreateStringHandleA),
    OF(DdeDisconnect), OF(DdeFreeStringHandle), OF(DdeInitializeA), OF(DdeUninitialize), OF(DefDlgProcA),
    OF(DefWindowProcA), OF(DeleteMenu), OF(DestroyWindow), OF(DialogBoxParamA), OF(DispatchMessageA), OF(DrawIcon),
    OF(DrawTextA), OF(EmptyClipboard), OF(EnableMenuItem), OF(EnableWindow), OF(EndDialog), OF(EndPaint),
    OF(EnumWindows), OF(EqualRect), OF(ExitWindowsEx), OF(FillRect), OF(FindWindowA), OF(GetCapture), OF(GetClassNameA),
    OF(GetClientRect), OF(GetCursorPos), OF(GetDC), OF(GetDlgItem), OF(GetDlgItemTextA), OF(GetFocus),
    OF(GetForegroundWindow), OF(GetKeyState), OF(GetLastActivePopup), OF(GetMenu), OF(GetMenuItemCount),
    OF(GetMessageA), OF(GetMessagePos), OF(GetParent), OF(GetSubMenu), OF(GetSysColor), OF(GetSystemMetrics),
    OF(GetWindow), OF(GetWindowLongA), OF(GetWindowRect), OF(GetWindowTextA), OF(GetWindowThreadProcessId),
    OF(InvalidateRect), OF(IsCharAlphaA), OF(IsDialogMessageA), OF(IsIconic), OF(IsWindow), OF(IsWindowEnabled),
    OF(IsWindowVisible), OF(KillTimer), OF(LoadAcceleratorsA), OF(LoadBitmapA), OF(LoadCursorA), OF(LoadIconA),
    OF(LoadMenuA), OF(MapDialogRect), OF(MapVirtualKeyA), OF(MapWindowPoints), OF(MessageBeep), OF(MessageBoxA),
    OF(MoveWindow), OF(OemToCharBuffA), OF(OpenClipboard), OF(PeekMessageA), OF(PostMessageA), OF(PostQuitMessage),
    OF(RedrawWindow), OF(RegisterClassA), OF(RegisterWindowMessageA), OF(ReleaseCapture), OF(ReleaseDC),
    OF(ScreenToClient), OF(SendDlgItemMessageA), OF(SendMessageA), OF(SetActiveWindow), OF(SetCapture),
    OF(SetClipboardData), OF(SetCursor), OF(SetDlgItemTextA), OF(SetFocus), OF(SetForegroundWindow), OF(SetTimer),
    OF(SetWindowLongA), OF(SetWindowPos), OF(SetWindowTextA), OF(ShowWindow), OF(TrackPopupMenu),
    OF(TranslateAcceleratorA), OF(TranslateMessage), OF(VkKeyScanA), OF(WinHelpA)
};

const Exports kUser =
{
    "USER32",
    s_user,
    sizeof s_user / sizeof *s_user
};

} // namespace updraft::win16
