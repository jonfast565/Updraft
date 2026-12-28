#include "Backdrop.h"

#include "NtSystem.h"
#include "resource.h"
#include "SystemDll.h"

#include <vector>

namespace updraft::win9x
{

// Without the task bar, which has to stay in reach.
RECT Backdrop::place()
{
    RECT all = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };

    const auto ask = SystemDll::find<decltype(::SystemParametersInfoA)>("user32.dll", "SystemParametersInfoA");
    if (ask && NtSystem::shell95())
    {
        ask(SPI_GETWORKAREA, 0, &all, 0);
    }

    return all;
}

HWND Backdrop::open(HINSTANCE program)
{
    constexpr const char* kClass = "UpdraftBackdrop";
    WNDCLASSA kind = {};
    kind.lpfnWndProc = &Backdrop::procedure;
    kind.hInstance = program;
    kind.hIcon = LoadIconA(program, MAKEINTRESOURCEA(IDI_UPDRAFT));
    kind.hCursor = LoadCursorA(nullptr, reinterpret_cast<const char*>(IDC_ARROW));
    kind.lpszClassName = kClass;

    RegisterClassA(&kind);

    const RECT at = place();
    const HWND window =
        CreateWindowExA(0, kClass, "Updraft Setup", WS_POPUP | WS_CLIPCHILDREN, int(at.left), int(at.top),
                        int(at.right - at.left), int(at.bottom - at.top), nullptr, nullptr, program, nullptr);

    if (window)
    {
        ShowWindow(window, SW_SHOW);
        RedrawWindow(window, nullptr, nullptr, RDW_UPDATENOW);
    }

    return window;
}

LRESULT CALLBACK Backdrop::procedure(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_ERASEBKGND)
    {
        return 1;
    }

    if (message == WM_PAINT)
    {
        paint(window);
        return 0;
    }

    if (message == WM_CLOSE) // Alt+F4 here means the wizard
    {
        const HWND wizard = GetLastActivePopup(window);

        return wizard == window ? 0 : SendMessageA(wizard, WM_CLOSE, 0, 0);
    }

    return DefWindowProcA(window, message, w, l);
}

void Backdrop::paint(HWND window)
{
    PAINTSTRUCT how;
    const HDC on = BeginPaint(window, &how);
    RECT all;

    GetClientRect(window, &all);
    bands(on, all, how.rcPaint);
    name(on, all);
    EndPaint(window, &how);
}

// Blue at the top to black. A screen with 16 colours mixes each band from dots, and more bands would only show more of
// them.
int Backdrop::count(HDC on)
{
    const int bits = GetDeviceCaps(on, BITSPIXEL) * GetDeviceCaps(on, PLANES);

    return bits <= 4 ? 16 : bits <= 8 ? 64 : 128;
}

COLORREF Backdrop::blue(HDC on, int band)
{
    const int much = 255 - 255 * band / (count(on) - 1);

    return GetDeviceCaps(on, RASTERCAPS) & RC_PALETTE ? PALETTERGB(0, 0, much) : RGB(0, 0, much);
}

HPALETTE Backdrop::palette(HDC on)
{
    if (!(GetDeviceCaps(on, RASTERCAPS) & RC_PALETTE))
    {
        return nullptr;
    }

    const int colours = count(on);
    std::vector<char> space(sizeof(LOGPALETTE) + std::size_t(colours) * sizeof(PALETTEENTRY));
    auto* all = reinterpret_cast<LOGPALETTE*>(space.data());
    all->palVersion = 0x300;
    all->palNumEntries = WORD(colours);

    for (int i = 0; i < colours; ++i)
    {
        all->palPalEntry[i].peBlue = GetBValue(blue(on, i));
    }

    return CreatePalette(all);
}

void Backdrop::bands(HDC on, const RECT& all, const RECT& dirty)
{
    const int bands = count(on);
    const int high = int(all.bottom);
    const HPALETTE own = palette(on);
    const HPALETTE before = own ? SelectPalette(on, own, FALSE) : nullptr;

    if (own)
    {
        RealizePalette(on);
    }

    for (int i = 0; i < bands; ++i)
    {
        const RECT band = { all.left, high * i / bands, all.right, high * (i + 1) / bands };

        if (band.bottom < dirty.top || band.top > dirty.bottom)
        {
            continue;
        }

        const HBRUSH paint = CreateSolidBrush(blue(on, i));

        FillRect(on, &band, paint);
        DeleteObject(paint);
    }

    if (own)
    {
        SelectPalette(on, before, FALSE);
        DeleteObject(own);
    }
}

void Backdrop::name(HDC on, const RECT& all)
{
    const int high = int(all.bottom) / 9;
    LOGFONTA look = {};
    look.lfHeight = -high;
    look.lfWeight = FW_BOLD;
    look.lfItalic = TRUE;
    look.lfPitchAndFamily = FF_ROMAN | VARIABLE_PITCH;

    lstrcpynA(look.lfFaceName, "Times New Roman", sizeof look.lfFaceName);

    const HFONT font = CreateFontIndirectA(&look);
    const HGDIOBJ before = SelectObject(on, font);
    const int shadow = high / 16 + 1;
    const int at = high / 3;

    SetBkMode(on, TRANSPARENT);
    SetTextColor(on, RGB(0, 0, 0));
    TextOutA(on, at + shadow, at / 2 + shadow, "Updraft", 7);
    SetTextColor(on, RGB(255, 255, 255));
    TextOutA(on, at, at / 2, "Updraft", 7);
    SelectObject(on, before);
    DeleteObject(font);
}

} // namespace updraft::win9x
