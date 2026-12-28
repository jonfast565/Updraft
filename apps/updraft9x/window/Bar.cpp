#include "Bar.h"

#include "Look.h"

#include <string>

namespace updraft::win9x
{

void Bar::paint(const DRAWITEMSTRUCT& field, int percent)
{
    if (Look::old())
    {
        return flat(field.hDC, field.rcItem, percent);
    }

    sunken(field.hDC, field.rcItem, percent);
}

// As the setup programs of Windows 3.1: a black frame, one plain color, and the number in the middle in both colors.
void Bar::flat(HDC on, RECT where, int percent)
{
    FillRect(on, &where, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    InflateRect(&where, -1, -1);
    const std::string number = percent < 0 ? std::string() : std::to_string(percent) + "%";
    SIZE size = {};
    GetTextExtentPointA(on, number.data(), int(number.size()), &size);
    const int left = int(where.left + where.right - size.cx) / 2;
    const int top = int(where.top + where.bottom - size.cy) / 2;
    const long middle = where.left + (where.right - where.left) * (percent < 0 ? 0 : percent) / 100;
    const RECT done = { where.left, where.top, middle, where.bottom };
    const RECT rest = { middle, where.top, where.right, where.bottom };
    SetBkColor(on, GetSysColor(COLOR_HIGHLIGHT));
    SetTextColor(on, GetSysColor(COLOR_HIGHLIGHTTEXT));
    ExtTextOutA(on, left, top, ETO_OPAQUE | ETO_CLIPPED, &done, number.data(), UINT(number.size()), nullptr);
    SetBkColor(on, GetSysColor(COLOR_WINDOW));
    SetTextColor(on, GetSysColor(COLOR_WINDOWTEXT));
    ExtTextOutA(on, left, top, ETO_OPAQUE | ETO_CLIPPED, &rest, number.data(), UINT(number.size()), nullptr);
}

// As the one of Windows 95 looks: blocks in a sunken field.
void Bar::sunken(HDC on, RECT where, int percent)
{
    const HBRUSH shadow = CreateSolidBrush(GetSysColor(COLOR_BTNSHADOW));
    const HBRUSH light = CreateSolidBrush(GetSysColor(COLOR_BTNHIGHLIGHT));
    const HBRUSH face = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
    const HBRUSH block = CreateSolidBrush(GetSysColor(COLOR_HIGHLIGHT));
    FillRect(on, &where, light);
    RECT dark = { where.left, where.top, where.right - 1, where.bottom - 1 };
    FillRect(on, &dark, shadow);
    InflateRect(&where, -1, -1);
    FillRect(on, &where, face);
    InflateRect(&where, -1, -1);

    const int high = int(where.bottom - where.top);
    const int step = high * 2 / 3 + 2;
    const long end = where.left + (where.right - where.left) * (percent < 0 ? 0 : percent) / 100;
    for (long x = where.left; x < end; x += step)
    {
        const RECT one = { x, where.top, x + step - 2 < where.right ? x + step - 2 : where.right, where.bottom };
        FillRect(on, &one, block);
    }

    for (const HBRUSH brush : { shadow, light, face, block })
    {
        DeleteObject(brush);
    }
}

} // namespace updraft::win9x
