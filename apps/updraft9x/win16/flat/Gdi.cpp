// Drawing.
#include "Arg.h"
#include "Export.h"
#include "Exports.h"

#include <windows.h>

#include <cstdlib>
#include <cstring>

namespace
{

struct __attribute__((packed)) Font16
{
    std::int16_t height;
    std::int16_t width;
    std::int16_t escapement;
    std::int16_t orientation;
    std::int16_t weight;
    BYTE rest[8];
    char name[32];
};

static_assert(sizeof(Font16) == 50);

}

using namespace updraft::win16;

static unsigned u(int v)
{
    return unsigned(v);
}

template <typename T>
static T handle(std::uint32_t r)
{
    return T(r & 0xffff);
}

extern "C"
{
    BOOL WINAPI BitBlt(HDC to, int x, int y, int w, int h, HDC from, int a, int b, DWORD how)
    {
        return G16("BITBLT")(W(to), W(u(x)), W(u(y)), W(u(w)), W(u(h)), W(from), W(u(a)), W(u(b)), L(how)) & 0xffff;
    }

    BOOL WINAPI PatBlt(HDC to, int x, int y, int w, int h, DWORD how)
    {
        return G16("PATBLT")(W(to), W(u(x)), W(u(y)), W(u(w)), W(u(h)), L(how)) & 0xffff;
    }

    HBITMAP WINAPI CreateCompatibleBitmap(HDC dc, int w, int h)
    {
        return handle<HBITMAP>(G16("CREATECOMPATIBLEBITMAP")(W(dc), W(u(w)), W(u(h))));
    }

    HDC WINAPI CreateCompatibleDC(HDC dc)
    {
        return handle<HDC>(G16("CREATECOMPATIBLEDC")(W(dc)));
    }

    // 3.1 knows only pictures that start with their lowest row.
    HBITMAP WINAPI CreateDIBitmap(HDC dc, const BITMAPINFOHEADER* head, DWORD how, const void* bits,
                                  const BITMAPINFO* info, UINT use)
    {
        if (head->biHeight >= 0 || !bits)
        {
            return handle<HBITMAP>(G16("CREATEDIBITMAP")(W(dc), P(head), L(how), P(bits), P(info), W(use)));
        }

        const std::size_t row = std::size_t(head->biWidth * head->biBitCount + 31) / 32 * 4;
        const std::size_t rows = std::size_t(-head->biHeight);
        const std::size_t about =
            sizeof(BITMAPINFOHEADER) + (head->biBitCount <= 8 ? sizeof(RGBQUAD) << head->biBitCount : 0);
        char* turned = static_cast<char*>(malloc(row * rows + about));

        if (!turned)
        {
            return nullptr;
        }

        auto* own = reinterpret_cast<BITMAPINFO*>(turned + row * rows);

        std::memcpy(own, info, about);
        own->bmiHeader.biHeight = LONG(rows);

        for (std::size_t i = 0; i < rows; ++i)
        {
            std::memcpy(turned + (rows - 1 - i) * row, static_cast<const char*>(bits) + i * row, row);
        }

        const HBITMAP out = CreateDIBitmap(dc, &own->bmiHeader, how, turned, own, use);

        free(turned);
        return out;
    }

    HFONT WINAPI CreateFontIndirectA(const LOGFONTA* f)
    {
        Font16 s =
        {
            std::int16_t(f->lfHeight),
            std::int16_t(f->lfWidth),
            std::int16_t(f->lfEscapement),
            std::int16_t(f->lfOrientation),
            std::int16_t(f->lfWeight),
            {},
            {}
        };

        std::memcpy(s.rest, &f->lfItalic, 8);
        std::memcpy(s.name, f->lfFaceName, 32);
        return handle<HFONT>(G16("CREATEFONTINDIRECT")(P(&s)));
    }

    int WINAPI GetObjectA(HANDLE h, int size, LPVOID to) // of fonts only
    {
        Font16 s = {};

        if (size != sizeof(LOGFONTA) || !(G16("GETOBJECT")(W(h), W(unsigned(sizeof s)), P(&s)) & 0xffff))
        {
            return 0;
        }

        auto* f = static_cast<LOGFONTA*>(to);
        f->lfHeight = s.height;
        f->lfWidth = s.width;
        f->lfEscapement = s.escapement;
        f->lfOrientation = s.orientation;
        f->lfWeight = s.weight;

        std::memcpy(&f->lfItalic, s.rest, 8);
        std::memcpy(f->lfFaceName, s.name, 32);
        return size;
    }

    HPALETTE WINAPI CreatePalette(const LOGPALETTE* p)
    {
        return handle<HPALETTE>(G16("CREATEPALETTE")(P(p)));
    }

    HPALETTE WINAPI SelectPalette(HDC dc, HPALETTE p, BOOL behind)
    {
        return handle<HPALETTE>(U16("SELECTPALETTE")(W(dc), W(p), W(u(behind))));
    }

    UINT WINAPI RealizePalette(HDC dc)
    {
        return U16("REALIZEPALETTE")(W(dc)) & 0xffff;
    }

    UINT WINAPI GetSystemPaletteEntries(HDC dc, UINT first, UINT count, LPPALETTEENTRY to)
    {
        return G16("GETSYSTEMPALETTEENTRIES")(W(dc), W(first), W(count), P(to)) & 0xffff;
    }

    HBRUSH WINAPI CreateSolidBrush(COLORREF c)
    {
        return handle<HBRUSH>(G16("CREATESOLIDBRUSH")(L(c)));
    }

    BOOL WINAPI DeleteDC(HDC dc)
    {
        return G16("DELETEDC")(W(dc)) & 0xffff;
    }

    BOOL WINAPI DeleteObject(HGDIOBJ o)
    {
        return G16("DELETEOBJECT")(W(o)) & 0xffff;
    }

    HGDIOBJ WINAPI SelectObject(HDC dc, HGDIOBJ o)
    {
        return handle<HGDIOBJ>(G16("SELECTOBJECT")(W(dc), W(o)));
    }

    LONG WINAPI GetBitmapBits(HBITMAP b, LONG size, LPVOID to)
    {
        return size > 0xfff0 ? 0 : LONG(G16("GETBITMAPBITS")(W(b), L(DWORD(size)), P(to)));
    }

    int WINAPI GetDIBits(HDC dc, HBITMAP b, UINT first, UINT count, LPVOID to, LPBITMAPINFO info, UINT use)
    {
        return std::int16_t(G16("GETDIBITS")(W(dc), W(b), W(first), W(count), P(to), P(info), W(use)));
    }

    int WINAPI GetDeviceCaps(HDC dc, int i)
    {
        return std::int16_t(G16("GETDEVICECAPS")(W(dc), W(u(i))));
    }

    COLORREF WINAPI GetPixel(HDC dc, int x, int y)
    {
        return G16("GETPIXEL")(W(dc), W(u(x)), W(u(y)));
    }

    int WINAPI SetBkMode(HDC dc, int how)
    {
        return std::int16_t(G16("SETBKMODE")(W(dc), W(u(how))));
    }

    COLORREF WINAPI SetTextColor(HDC dc, COLORREF c)
    {
        return G16("SETTEXTCOLOR")(W(dc), L(c));
    }

    BOOL WINAPI TextOutA(HDC dc, int x, int y, LPCSTR s, int n)
    {
        return G16("TEXTOUT")(W(dc), W(u(x)), W(u(y)), P(s), W(u(n))) & 0xffff;
    }

    BOOL WINAPI GetTextExtentPointA(HDC dc, LPCSTR s, int n, LPSIZE to)
    {
        std::int16_t size[2] = {};
        const BOOL out = G16("GETTEXTEXTENTPOINT")(W(dc), P(s), W(u(n)), P(size)) & 0xffff;
        *to = { size[0], size[1] };

        return out;
    }
}

namespace updraft::win16
{

#define OF(NAME) { #NAME, reinterpret_cast<const void*>(&NAME) }

static const Export s_gdi[] =
{
    OF(BitBlt), OF(CreateCompatibleBitmap), OF(CreateCompatibleDC), OF(CreateDIBitmap), OF(CreateFontIndirectA),
    OF(CreatePalette), OF(CreateSolidBrush), OF(DeleteDC), OF(DeleteObject), OF(GetBitmapBits), OF(GetDIBits),
    OF(GetDeviceCaps), OF(GetObjectA), OF(GetPixel), OF(GetSystemPaletteEntries), OF(GetTextExtentPointA), OF(PatBlt),
    OF(RealizePalette), OF(SelectObject), OF(SelectPalette), OF(SetBkMode), OF(SetTextColor), OF(TextOutA)
};

const Exports kGdi =
{
    "GDI32",
    s_gdi,
    sizeof s_gdi / sizeof *s_gdi
};

} // namespace updraft::win16
