#include "Mac9Screen.h"

#include "InFront.h"
#include "MacSystem.h"
#include "Nudge.h"
#include "Question.h"
#include "updraft/base/Text.h"
#include "updraft/desk/Rect.h"
#include "updraft/stuffit/Charset.h"

#include <LowMem.h>
#include <algorithm>

namespace updraft::macos9
{

using Layout = legacy::Screen::Layout;

// Black on white, without which CopyBits changes the colors. Nothing is drawn into it.
class Mac9Screen::Port
{
public:
    Port()
    {
        GetPort(&m_before);
        MacSystem::color() ? OpenCPort(&m_port) : OpenPort(reinterpret_cast<GrafPtr>(&m_port));
    }

    ~Port()
    {
        SetPort(m_before);
        MacSystem::color() ? CloseCPort(&m_port) : ClosePort(reinterpret_cast<GrafPtr>(&m_port));
    }

    Port(const Port&) = delete;
    Port& operator=(const Port&) = delete;

private:
    GrafPtr m_before = nullptr;
    CGrafPort m_port;
};

legacy::Screen::Answer Mac9Screen::ask(const Question& q)
{
    const Nudge nudge;
    const InFront front(onEvent);

    return macos9::Question::allow(q.who + " wants to " + q.what + ".", q);
}

// An alert has room for 255 bytes: a longer text goes on in the next one.
legacy::Host::Heard Mac9Screen::tell(const legacy::Host::Notice& n)
{
    using Heard = legacy::Host::Heard;

    constexpr std::size_t kRoom = 240;
    const Nudge nudge;
    const InFront front(onEvent);

    const auto shown = [](const std::string& s)
    {
        return base::Text::replaceAll(legacy::Charset::display(s, legacy::Charset::Name::MacRoman), "\n", "\r");
    };

    const std::string title = shown(n.title);
    const std::string text = shown(n.text + "\n\nFrom " + n.who);
    for (std::size_t at = 0; at < text.size();)
    {
        std::size_t count = std::min(kRoom, text.size() - at);

        const std::size_t space = text.find_last_of(" \r", at + count);
        if (at + count < text.size() && space != std::string::npos && space > at)
        {
            count = space - at + 1;
        }

        const bool last = at + count >= text.size();
        const Heard heard =
            macos9::Question::hear(title, text.substr(at, count), last ? n.yes : std::string(), n.seconds);
        if (last || heard == Heard::Nobody)
        {
            return heard;
        }

        at += count;
    }

    return Heard::Closed;
}

void Mac9Screen::show(const Banner& banner)
{
    if (!m_banner.there())
    {
        InitCursor(); // it was the watch
        m_input.start();
    }

    m_banner.show(banner);
}

void Mac9Screen::hide()
{
    m_input.stop();
    m_banner.hide();
}

void Mac9Screen::idle(int milliseconds)
{
    EventRecord event;

    MacInput::alive();

    if (WaitNextEvent(everyEvent, &event, std::max(1, milliseconds * 60 / 1000), nullptr) && !m_banner.takes(event) &&
        onEvent)
    {
        onEvent(event);
    }

    MacInput::alive();
    m_banner.refresh();
}

std::uint64_t Mac9Screen::milliseconds() const
{
    return std::uint64_t(TickCount()) * 1000 / 60;
}

bool Mac9Screen::inject(const desk::InputEvent& event)
{
    return m_input.inject(event, m_shape.width, m_shape.height);
}

std::string Mac9Screen::problem(bool)
{
    return MacSystem::color() && !GetMainDevice() ? "view-unsupported" : "";
}

legacy::Screen::Shape Mac9Screen::shape()
{
    const Rect& all = qd.screenBits.bounds;
    m_shape =
    {
        all.right - all.left,
        all.bottom - all.top,
        Layout::Bits1,
        {
            0xFFFFFF,
            0
        }
    };

    m_white = 0;
    m_black = 1;

    if (!MacSystem::color())
    {
        return m_shape;
    }

    const GDHandle device = GetMainDevice();

    if (!device) // a Mac without a monitor may have none
    {
        m_shape.width = 0;
        m_shape.height = 0;
        return m_shape;
    }

    const PixMapHandle map = (**device).gdPMap;

    switch ((**map).pixelSize)
    {
    case 1:
        break;
    case 2:
        m_shape.layout = Layout::Bits2;
        break;
    case 4:
        m_shape.layout = Layout::Bits4;
        break;
    case 8:
        m_shape.layout = Layout::Bits8;
        break;
    case 16:
        m_shape.layout = Layout::Rgb555Big;
        break;
    case 32:
        m_shape.layout = Layout::Xrgb32;
        break;
    default:
        return m_shape = {};
    }

    m_shape.palette.clear();

    if ((**map).pixelSize > 8)
    {
        return m_shape;
    }

    readPalette(map);
    findBlackAndWhite();
    return m_shape;
}

void Mac9Screen::readPalette(PixMapHandle map)
{
    const ColorTable& colors = **(**map).pmTable;

    m_shape.palette.assign(std::size_t(1) << (**map).pixelSize, 0);

    constexpr unsigned kOfADevice = 0x8000; // then the place in the table is the number
    for (int i = 0; i <= colors.ctSize; ++i)
    {
        const ColorSpec& spec = colors.ctTable[i];
        const std::size_t number = colors.ctFlags & kOfADevice ? std::size_t(i) : std::size_t(spec.value & 0xFF);
        if (number < m_shape.palette.size())
        {
            m_shape.palette[number] =
                std::uint32_t(spec.rgb.red >> 8) << 16 | std::uint32_t(spec.rgb.green >> 8) << 8 | spec.rgb.blue >> 8;
        }
    }
}

void Mac9Screen::findBlackAndWhite()
{
    const auto light = [](std::uint32_t color)
    {
        return (color >> 16) + (color >> 8 & 0xFF) + (color & 0xFF);
    };

    const auto isBefore = [&](std::uint32_t a, std::uint32_t b)
    {
        return light(a) < light(b);
    };

    const auto [darkest, lightest] = std::minmax_element(m_shape.palette.begin(), m_shape.palette.end(), isBefore);

    m_black = unsigned(darkest - m_shape.palette.begin());
    m_white = unsigned(lightest - m_shape.palette.begin());
}

const std::uint8_t* Mac9Screen::rows(int from, int count, int* stride)
{
    const int bits = m_shape.layout == Layout::Bits1    ? 1
                     : m_shape.layout == Layout::Bits2  ? 2
                     : m_shape.layout == Layout::Bits4  ? 4
                     : m_shape.layout == Layout::Bits8  ? 8
                     : m_shape.layout == Layout::Xrgb32 ? 32
                                                        : 16;
    *stride = (m_shape.width * bits + 31) / 32 * 4;

    m_rows.resize(std::size_t(*stride * count));

    const Rect strip = { short(from), 0, short(from + count), short(m_shape.width) };

    copy(strip, *stride);
    drawPointer(strip, *stride);
    return m_rows.data();
}

void Mac9Screen::copy(const Rect& strip, int stride)
{
    const Port port;

    if (!MacSystem::color())
    {
        BitMap to = { reinterpret_cast<Ptr>(m_rows.data()), short(stride), strip };

        return CopyBits(&qd.screenBits, &to, &strip, &strip, srcCopy, nullptr);
    }

    const GDHandle before = GetGDevice();
    const GDHandle screen = GetMainDevice();

    SetGDevice(screen);

    const PixMapHandle from = (**screen).gdPMap;
    const SignedByte state = HGetState(Handle(from));

    HLock(Handle(from));

    PixMap to = **from; // the same depth and colors, so nothing is converted
    to.baseAddr = reinterpret_cast<Ptr>(m_rows.data());
    to.rowBytes = short(stride | 0x8000);
    to.bounds = strip;

    CopyBits(reinterpret_cast<BitMap*>(*from), reinterpret_cast<BitMap*>(&to), &strip, &strip, srcCopy, nullptr);
    HSetState(Handle(from), state);
    SetGDevice(before);
}

// CopyBits takes the pointer off the screen before it reads. This is the black and white one, which every colored one
// has too.
void Mac9Screen::drawPointer(const Rect& strip, int stride)
{
    const Cursor pointer = *reinterpret_cast<const Cursor*>(0x0844); // TheCrsr

    if (!LMGetCrsrVis())
    {
        return;
    }

    const Point at = LMGetMouseLocation2();
    for (int y = 0; y < 16; ++y)
    {
        const int row = at.v - pointer.hotSpot.v + y;

        if (row < strip.top || row >= strip.bottom)
        {
            continue;
        }

        drawPointerRow(pointer, y, at.h - pointer.hotSpot.h, m_rows.data() + (row - strip.top) * stride);
    }
}

void Mac9Screen::drawPointerRow(const Cursor& pointer, int y, int left, std::uint8_t* to) const
{
    for (int x = 0; x < 16; ++x)
    {
        const int bit = 0x8000 >> x;
        const int column = left + x;
        const bool black = pointer.data[y] & bit;
        if (column >= 0 && column < m_shape.width && (black || pointer.mask[y] & bit))
        {
            dot(to, column, black);
        }
    }
}

void Mac9Screen::dot(std::uint8_t* row, int x, bool black) const
{
    if (m_shape.layout == Layout::Xrgb32)
    {
        std::fill_n(row + 4 * x, 4, std::uint8_t(black ? 0 : 0xFF));
        return;
    }

    if (m_shape.layout == Layout::Rgb555Big)
    {
        std::fill_n(row + 2 * x, 2, std::uint8_t(black ? 0 : 0xFF));
        return;
    }

    const int bits = m_shape.layout == Layout::Bits1   ? 1
                     : m_shape.layout == Layout::Bits2 ? 2
                     : m_shape.layout == Layout::Bits4 ? 4
                                                       : 8;
    const int shift = 8 - bits - x * bits % 8;
    std::uint8_t& to = row[x * bits / 8];
    to = std::uint8_t((to & ~(((1 << bits) - 1) << shift)) | (black ? m_black : m_white) << shift);
}

} // namespace updraft::macos9
