#include "WinScreen.h"

#include "NtSystem.h"
#include "ScreenDc.h"
#include "ShareQuestion.h"
#include "SystemDll.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace updraft::win9x
{

using Layout = legacy::Screen::Layout;

namespace
{

constexpr const char* kUser = "user32.dll";

}

std::string WinScreen::problem(bool control)
{
    wholePixels();

    if (seenByNobody())
    {
        return "view-unsupported";
    }

    if (locked())
    {
        return "locked";
    }

    // Windows 95 has a screen before anybody signed in. The Program Manager and Explorer both have this window.
    if (!NtSystem::win31() && !FindWindowA("Progman", nullptr))
    {
        return "no-user";
    }

    if (hiddenByDos() || !readable())
    {
        return "view-unsupported";
    }

    return control && !m_input.there() ? "control-unsupported" : "";
}

legacy::Screen::Answer WinScreen::ask(const Question& question)
{
    const Answer answer = ShareQuestion::ask(question);

    if (answer != Answer::Allowed)
    {
        m_input.end();
    }

    return answer;
}

void WinScreen::hide()
{
    m_input.end();
    m_banner.hide();
}

bool WinScreen::seenByNobody()
{
    using Station = HWINSTA WINAPI();
    using Information = BOOL WINAPI(HANDLE, int, void*, DWORD, DWORD*);

    if (NtSystem::version() == 0)
    {
        return false;
    }

    const auto station = SystemDll::find<Station>(kUser, "GetProcessWindowStation");
    const auto ask = SystemDll::find<Information>(kUser, "GetUserObjectInformationA");
    USEROBJECTFLAGS f = {};

    return station && ask && ask(station(), UOI_FLAGS, &f, sizeof f, nullptr) && !(f.dwFlags & WSF_VISIBLE);
}

// A DOS program with the whole screen: Windows then says that it copied something and did not, and nobody would see the
// banner.
bool WinScreen::readable()
{
    const ScreenDc screen;
    const HDC dc = CreateCompatibleDC(screen);
    const HBITMAP two = CreateCompatibleBitmap(screen, 2, 1);

    if (!dc || !two)
    {
        return false;
    }

    const HGDIOBJ before = SelectObject(dc, two);

    PatBlt(dc, 0, 0, 1, 1, BLACKNESS);
    PatBlt(dc, 1, 0, 1, 1, WHITENESS);

    for (const int x : { 0, 1 })
    {
        BitBlt(dc, x, 0, 1, 1, screen, 0, 0, SRCCOPY); // the same place twice
    }

    const bool same = GetPixel(dc, 0, 0) == GetPixel(dc, 1, 0);

    SelectObject(dc, before);
    DeleteObject(two);
    DeleteDC(dc);
    return same;
}

// Windows 3.1's screen driver may go on drawing into a memory that nobody sees, so readable() is not enough there. A
// DOS program with the whole screen is the active window all the same, but as an icon; one that is only chosen on the
// desktop is taken for that, too.
bool WinScreen::hiddenByDos()
{
    char kind[8] = {};
    const HWND active = NtSystem::win31() ? GetForegroundWindow() : nullptr;

    return active && GetClassNameA(active, kind, sizeof kind) && lstrcmpiA(kind, "tty") == 0 &&
           (IsIconic(active) || !IsWindowVisible(active));
}

// While NT is locked, or asks for an administrator, another desktop than the person's has the input. NT 3.1 can't be
// asked.
bool WinScreen::locked()
{
    using Open = HDESK WINAPI(DWORD, BOOL, ACCESS_MASK);
    using Close = BOOL WINAPI(HDESK);
    using Information = BOOL WINAPI(HANDLE, int, void*, DWORD, DWORD*);
    const auto open = NtSystem::version() > 0 ? SystemDll::find<Open>(kUser, "OpenInputDesktop") : nullptr;
    const auto close = SystemDll::find<Close>(kUser, "CloseDesktop");
    const auto ask = SystemDll::find<Information>(kUser, "GetUserObjectInformationA");

    if (!open || !close || !ask)
    {
        return false;
    }

    const HDESK desk = open(0, FALSE, DESKTOP_READOBJECTS);
    char name[64] = {};
    const bool ordinary =
        desk && ask(desk, UOI_NAME, name, sizeof name - 1, nullptr) && lstrcmpiA(name, "Default") == 0;

    if (desk)
    {
        close(desk);
    }

    return !ordinary;
}

// From Vista on, Windows tells a program that does not know large screens a smaller size than they have.
void WinScreen::wholePixels()
{
    static const bool done = []
    {
        const auto tell = SystemDll::find<BOOL WINAPI()>(kUser, "SetProcessDPIAware");

        return tell && tell();
    }();

    static_cast<void>(done);
}

void WinScreen::pump()
{
    MSG message;
    while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE))
    {
        if (m_banner.takes(message))
        {
            continue;
        }

        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
}

void WinScreen::idle(int milliseconds)
{
    constexpr DWORD kStep = 10;
    const DWORD began = GetTickCount();
    for (pump(); GetTickCount() - began < DWORD(milliseconds); pump())
    {
        if (!NtSystem::win31())
        {
            Sleep(kStep); // there, looking for messages lets the others go on
        }
    }

    m_banner.refresh();
}

// Windows' own starts again after 49 days.
std::uint64_t WinScreen::milliseconds() const
{
    static DWORD last = GetTickCount();
    static std::uint64_t all = last;
    const DWORD now = GetTickCount();
    all += DWORD(now - last);
    last = now;

    return all;
}

void WinScreen::forget()
{
    if (m_strip)
    {
        DeleteObject(m_strip);
    }

    if (m_dc)
    {
        DeleteDC(m_dc);
    }

    m_strip = nullptr;
    m_dc = nullptr;
}

legacy::Screen::Shape WinScreen::shape()
{
    const ScreenDc screen;

    const int bits = GetDeviceCaps(screen, BITSPIXEL) * GetDeviceCaps(screen, PLANES);
    const bool numbers = bits == 8 && (GetDeviceCaps(screen, RASTERCAPS) & RC_PALETTE);
    const Layout layout = bits == 1   ? Layout::Bits1
                          : bits == 4 ? Layout::Bits4
                          : numbers   ? Layout::Bits8
                                      : Layout::Bgr24;
    const int width = GetSystemMetrics(SM_CXSCREEN);
    const int height = GetSystemMetrics(SM_CYSCREEN);
    if (!m_strip || width != m_shape.width || height != m_shape.height || layout != m_shape.layout)
    {
        forget();
        m_dc = CreateCompatibleDC(screen);

        m_shape =
        {
            width,
            height,
            layout,
            {}
        };

        m_strip = CreateCompatibleBitmap(screen, width, stripRows());

        if (!m_dc || !m_strip)
        {
            forget();
            return m_shape = {};
        }
    }

    m_shape.palette = palette(screen);
    return m_shape;
}

WinScreen::Header WinScreen::header(int rows) const
{
    Header header = {};
    header.head.biSize = sizeof header.head;
    header.head.biWidth = m_shape.width;
    header.head.biHeight = rows;
    header.head.biPlanes = 1;
    header.head.biBitCount = m_shape.layout == Layout::Bits1 ? 1 : m_shape.layout == Layout::Bits4 ? 4 : 24;

    return header;
}

std::vector<std::uint32_t> WinScreen::palette(HDC screen) const
{
    std::vector<std::uint32_t> out;

    if (m_shape.layout == Layout::Bgr24)
    {
        return out;
    }

    if (m_shape.layout == Layout::Bits8)
    {
        PALETTEENTRY e[256] = {};

        GetSystemPaletteEntries(screen, 0, 256, e);

        for (const PALETTEENTRY& c : e)
        {
            out.push_back(std::uint32_t(c.peRed) << 16 | std::uint32_t(c.peGreen) << 8 | c.peBlue);
        }

        return out;
    }

    Header currentHeader = header(stripRows()); // Windows writes them beside the pixels
    std::vector<std::uint8_t> row(std::size_t(m_shape.width + 31) / 8 * 4);

    GetDIBits(screen, m_strip, 0, 1, row.data(), reinterpret_cast<BITMAPINFO*>(&currentHeader), DIB_RGB_COLORS);

    for (int i = 0; i < 1 << currentHeader.head.biBitCount; ++i)
    {
        out.push_back(std::uint32_t(currentHeader.colors[i].rgbRed) << 16 |
                      std::uint32_t(currentHeader.colors[i].rgbGreen) << 8 | currentHeader.colors[i].rgbBlue);
    }

    return out;
}

const std::uint8_t* WinScreen::rows(int from, int count, int* stride)
{
    const ScreenDc screen;

    if (!m_strip || count > kMostRows)
    {
        return nullptr;
    }

    *stride = this->stride();

    m_rows.resize(std::size_t(*stride) * std::size_t(count));

    for (int done = 0, n = 0; done < count; done += n)
    {
        n = std::min(count - done, stripRows());

        if (!copy(screen, from + done, n, m_rows.data() + done * *stride))
        {
            return nullptr;
        }
    }

    return m_rows.data();
}

int WinScreen::stride() const
{
    return m_shape.layout == Layout::Bits8 ? (m_shape.width + 1) / 2 * 2
                                           : (m_shape.width * header(1).head.biBitCount + 31) / 32 * 4;
}

// Windows before NT has a 16-bit GDI: nothing it copies there is larger than one of its segments.
int WinScreen::stripRows() const
{
    constexpr int kSegment = 0xFFFF;
    const int row = m_shape.layout == Layout::Bgr24 ? 4 * m_shape.width : stride(); // as Windows may keep it

    return NtSystem::version() > 0 ? kMostRows : std::clamp(kSegment / std::max(1, row), 1, kMostRows);
}

bool WinScreen::copy(HDC screen, int from, int count, std::uint8_t* to)
{
    // Windows 2000 and XP leave see-through windows out unless they are asked for.
    const DWORD all = NtSystem::version() == 5 ? 0x40000000 : 0; // CAPTUREBLT
    const HGDIOBJ before = SelectObject(m_dc, m_strip);
    const bool copied = BitBlt(m_dc, 0, 0, m_shape.width, count, screen, 0, from, SRCCOPY | all);

    if (copied)
    {
        drawPointer(from);
    }

    SelectObject(m_dc, before);
    return copied && read(count, to);
}

bool WinScreen::read(int count, std::uint8_t* to)
{
    const int stride = this->stride();

    const LONG size = LONG(stride) * count;

    // With 256 colors the numbers are wanted as they are; GetDIBits would look for the nearest color of another
    // palette.
    if (m_shape.layout == Layout::Bits8)
    {
        return GetBitmapBits(m_strip, size, to) == size;
    }

    const ScreenDc screen;
    Header currentHeader = header(stripRows());
    if (GetDIBits(screen, m_strip, UINT(stripRows() - count), UINT(count), to,
                  reinterpret_cast<BITMAPINFO*>(&currentHeader), DIB_RGB_COLORS) != count)
    {
        return false;
    }

    for (int top = 0, bottom = count - 1; top < bottom; ++top, --bottom) // Windows starts with the lowest row
    {
        std::swap_ranges(to + top * stride, to + (top + 1) * stride, to + bottom * stride);
    }

    return true;
}

// Before Windows 98 and NT 4 SP 3 nobody can ask which pointer another program shows: then it is the arrow.
void WinScreen::drawPointer(int from) const
{
    static const auto ask = SystemDll::find<decltype(::GetCursorInfo)>(kUser, "GetCursorInfo");
    static const auto look = SystemDll::find<decltype(::GetIconInfo)>(kUser, "GetIconInfo");
    CURSORINFO c = {};
    c.cbSize = sizeof c;

    if (!ask || !ask(&c))
    {
        c.flags = CURSOR_SHOWING;
        c.hCursor = LoadCursorA(nullptr, reinterpret_cast<LPCSTR>(IDC_ARROW));
        GetCursorPos(&c.ptScreenPos);
    }

    if (!(c.flags & CURSOR_SHOWING) || !c.hCursor)
    {
        return;
    }

    ICONINFO i = {};

    if (look && look(c.hCursor, &i))
    {
        if (i.hbmMask)
        {
            DeleteObject(i.hbmMask);
        }

        if (i.hbmColor)
        {
            DeleteObject(i.hbmColor);
        }
    }

    DrawIcon(m_dc, c.ptScreenPos.x - int(i.xHotspot), c.ptScreenPos.y - int(i.yHotspot) - from, c.hCursor);
}

} // namespace updraft::win9x
