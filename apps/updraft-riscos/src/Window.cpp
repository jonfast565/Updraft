#include "Window.h"

#include "Desktop.h"

#include <cstdint>
#include <algorithm>
#include <cstring>
#include <kernel.h>
#include <swis.h>

namespace updraft::riscos
{

namespace
{

constexpr int kTask = 0x4b534154;     // "TASK"
constexpr std::size_t kLongest = 256; // of a text in an icon
constexpr unsigned kText = 1;
constexpr unsigned kSprite = 2;
constexpr unsigned kBorder = 4;
constexpr unsigned kMiddle = 8;
constexpr unsigned kCentred = 16;
constexpr unsigned kFilled = 32;
constexpr unsigned kElsewhere = 256;
constexpr unsigned kRight = 512;
constexpr unsigned kChosen = 1U << 21;
constexpr unsigned kShaded = 1U << 22;
constexpr unsigned kGone = 1U << 23;
constexpr unsigned kBlack = 7U << 24;
constexpr unsigned kGrey = 1U << 28;
constexpr unsigned kGreen = 10U << 28;
constexpr unsigned kClick = 3U << 12;                 // tells of each click
constexpr unsigned kOneOfThem = 11U << 12 | 1U << 16; // the Wimp lets go of the others
constexpr unsigned kWritable = 15U << 12;

} // namespace

int Window::pointer(const void* p)
{
    return int(reinterpret_cast<std::intptr_t>(p));
}

const char* Window::validation(Look look)
{
    switch (look)
    {
    case Look::Group:
        return "R4";
    case Look::Well:
        return "R2";
    case Look::Button:
    case Look::Tab:
        return "R5,3";
    case Look::Default:
        return "R6,3";
    case Look::PopUp:
        return "R5;sgright,pgright";
    case Look::Check:
        return "Soptoff,opton";
    case Look::Field:
        return "KNTA;Pptr_write";
    case Look::Secret:
        return "KNTA;D*;Pptr_write";
    case Look::Note:
        return "Sinformation";
    case Look::Warning:
        return "Swarning";
    case Look::Error:
        return "Serror";
    default:
        return "";
    }
}

unsigned Window::flags(const Icon& icon)
{
    const unsigned state = (icon.can ? 0 : kShaded) | (icon.on ? kChosen : 0) | (icon.visible ? 0 : kGone);
    const unsigned plain = kText | kElsewhere | kCentred | kBlack | state;
    switch (icon.look)
    {
    case Look::Label:
        return plain;
    case Look::Title:
        return plain | kFilled | kGrey;
    case Look::Right:
        return plain | kRight;
    case Look::Group:
        return plain | kBorder | kGrey;
    case Look::Well:
        return plain | kBorder | kFilled;
    case Look::Bar:
        return plain | kFilled | kGreen;
    case Look::Button:
    case Look::Default:
        return plain | kBorder | kFilled | kGrey | kMiddle | kClick;
    case Look::Tab:
        return plain | kBorder | kFilled | kGrey | kMiddle | kOneOfThem;
    case Look::PopUp:
        return plain | kSprite | kBorder | kFilled | kGrey | kMiddle | kClick;
    case Look::Check:
        return plain | kSprite | kFilled | kGrey | kClick;
    case Look::Field:
    case Look::Secret:
        return plain | kBorder | kFilled | kWritable;
    default:
        return plain | kSprite | kMiddle;
    }
}

Window::Window(Style style)
    : m_style(std::move(style)),
      m_high(m_style.high)
{
    constexpr unsigned kNew = 1U << 31;
    constexpr unsigned kMoves = 1U << 1;
    constexpr unsigned kBack = 1U << 24;
    constexpr unsigned kClose = 1U << 25;
    constexpr unsigned kTitle = 1U << 26;
    constexpr unsigned kScroll = 1U << 28;
    const bool pane = m_style.inside != nullptr;
    unsigned char colours[8] = { 7, 2, 7, (unsigned char)m_style.paper, 3, 1, 12, 0 };
    int block[22] = {};

    if (pane)
    {
        colours[0] = 0xff; // no frame
    }

    block[2] = m_style.wide;
    block[3] = m_style.high;
    block[6] = -1;
    block[7] = int(kNew | kMoves | (m_style.scrolls ? kScroll : 0) |
                   (pane ? 0 : kTitle | (m_style.closes ? kBack | kClose : 0)));
    std::memcpy(&block[8], colours, sizeof colours);
    block[11] = -m_high;
    block[12] = m_style.wide;
    block[14] = int(kText | kMiddle | kCentred | kElsewhere | kBlack);
    block[15] = int(kClick);
    block[16] = 1; // sprites are the Wimp's
    block[18] = pointer(m_style.title.c_str());
    block[19] = -1;
    block[20] = int(m_style.title.size()) + 1;
    _swix(Wimp_CreateWindow, _IN(1) | _OUT(0), block, &m_handle);
    Desktop::add(m_handle, this);
}

Window::~Window()
{
    Desktop::drop(m_handle);
    _swix(Wimp_DeleteWindow, _IN(1), &m_handle);
}

int Window::add(Look look, const Box& at, const std::string& text)
{
    auto icon = std::make_unique<Icon>();

    icon->look = look;
    icon->at = at;
    icon->validation = validation(look);

    icon->text.assign(kLongest, 0);
    text.copy(icon->text.data(), kLongest - 1);

    int block[9] =
    {
        m_handle, at.x, -(at.y + at.high), at.x + at.wide, -at.y, int(flags(*icon)), pointer(icon->text.data()),
        icon->validation.empty() ? -1 : pointer(icon->validation.c_str()), int(kLongest)
    };

    int number = -1;

    hidden(false); // the Wimp would give away the number of one that is hidden
    _swix(Wimp_CreateIcon, _INR(0, 1) | _OUT(0), 0, block, &number);
    m_icons.push_back(std::move(icon));
    hidden(true);
    return number;
}

void Window::hidden(bool stay) const
{
    for (std::size_t i = 0; i < m_icons.size(); ++i)
    {
        if (!m_icons[i]->visible)
        {
            change(int(i), stay ? kGone : 0, kGone);
        }
    }
}

void Window::change(int icon, unsigned set, unsigned mask) const
{
    const int block[4] = { m_handle, icon, int(set), int(mask) };

    _swix(Wimp_SetIconState, _IN(1), block);
}

std::string Window::text(int icon) const
{
    return m_icons[std::size_t(icon)]->text.data();
}

void Window::text(int number, const std::string& text)
{
    Icon& icon = *m_icons[std::size_t(number)];

    if (text.substr(0, kLongest - 1) == icon.text.data())
    {
        return;
    }

    std::ranges::fill(icon.text, 0);
    text.copy(icon.text.data(), kLongest - 1);
    force(icon.at);

    int caret[6] = {};
    if (_swix(Wimp_GetCaretPosition, _IN(1), caret) || caret[0] != m_handle || caret[1] != number)
    {
        return;
    }

    takeKeys(number); // it would stand behind the end of the new text
}

void Window::enable(int number, bool can)
{
    Icon& icon = *m_icons[std::size_t(number)];
    if (icon.can != can)
    {
        icon.can = can;
        change(number, can ? 0 : kShaded, kShaded);
    }
}

void Window::select(int number, bool on)
{
    Icon& icon = *m_icons[std::size_t(number)];
    if (icon.on != on)
    {
        icon.on = on;
        change(number, on ? kChosen : 0, kChosen);
    }
}

void Window::show(int number, bool visible)
{
    Icon& icon = *m_icons[std::size_t(number)];

    if (icon.visible == visible)
    {
        return;
    }

    icon.visible = visible;
    change(number, visible ? 0 : kGone, kGone);
    force(icon.at);
}

void Window::move(int number, const Box& at)
{
    Icon& icon = *m_icons[std::size_t(number)];

    if (icon.at == at)
    {
        return;
    }

    force(icon.at);
    icon.at = at;
    _swix(Wimp_ResizeIcon, _INR(0, 5), m_handle, number, at.x, -(at.y + at.high), at.x + at.wide, -at.y);
    force(at);
}

void Window::fill(int bar, const Box& all, int percent)
{
    constexpr int kEdge = 4; // of the well it lies in
    const int wide = (all.wide - 2 * kEdge) * std::clamp(percent, 0, 100) / 100;

    move(bar, { all.x + kEdge, all.y + kEdge, wide, all.high - 2 * kEdge });
    show(bar, wide > 0);
}

void Window::open()
{
    int state[9] = { m_handle };

    if (_swix(Wimp_GetWindowState, _IN(1), state))
    {
        return;
    }

    if (!m_placed)
    {
        constexpr int kAcross = 11; // of OS_ReadModeVariable
        constexpr int kUp = 12;
        int across = 0;
        int up = 0;
        int unitX = 0;
        int unitY = 0;

        _swix(OS_ReadModeVariable, _INR(0, 1) | _OUT(2), -1, kAcross, &across);
        _swix(OS_ReadModeVariable, _INR(0, 1) | _OUT(2), -1, kUp, &up);
        _swix(OS_ReadModeVariable, _INR(0, 1) | _OUT(2), -1, 4, &unitX);
        _swix(OS_ReadModeVariable, _INR(0, 1) | _OUT(2), -1, 5, &unitY);

        const int high = std::min(m_style.high, ((up + 1) << unitY) - 200);

        state[1] = std::max(0, (((across + 1) << unitX) - m_style.wide) / 2);
        state[2] = std::max(100, (((up + 1) << unitY) - high) / 2);
        state[3] = state[1] + m_style.wide;
        state[4] = state[2] + high;
        m_placed = true;
    }

    state[7] = -1; // in front
    put(state);
}

void Window::openIn(const Box& at)
{
    int above[9] = { m_style.inside->m_handle };
    int state[9] = { m_handle };

    if (_swix(Wimp_GetWindowState, _IN(1), above) || _swix(Wimp_GetWindowState, _IN(1), state))
    {
        return;
    }

    const int left = above[1] - above[5];
    const int top = above[4] - above[6];
    constexpr int kBarWide = 40; // of a scroll bar, which is outside

    state[1] = left + at.x;
    state[2] = top - at.y - at.high;
    state[3] = left + at.x + at.wide - (m_style.scrolls ? kBarWide : 0);
    state[4] = top - at.y;
    state[7] = -1;
    m_seen = at;
    m_open = true;
    size(m_high);
    _swix(Wimp_OpenWindow, _INR(1, 4), state, kTask, m_style.inside->m_handle, 0);
}

void Window::put(int* state)
{
    m_open = true;
    _swix(Wimp_OpenWindow, _IN(1), state);
    m_seen.wide = state[3] - state[1];
    m_seen.high = state[4] - state[2];
}

void Window::reopen(int* block)
{
    if (m_style.inside)
    {
        _swix(Wimp_OpenWindow, _INR(1, 4), block, kTask, m_style.inside->m_handle, 0);
    }
    else
    {
        put(block);
    }
}

void Window::close()
{
    if (m_open)
    {
        _swix(Wimp_CloseWindow, _IN(1), &m_handle);
    }

    m_open = false;
}

void Window::size(int high)
{
    m_high = high;

    const int extent[4] = { 0, -std::max(high, m_seen.high), m_style.wide, 0 };

    _swix(Wimp_SetExtent, _INR(0, 1), m_handle, extent);
}

void Window::force() const
{
    force({ 0, 0, m_style.wide, std::max(m_high, m_seen.high) });
}

void Window::force(const Box& at) const
{
    if (m_open)
    {
        _swix(Wimp_ForceRedraw, _INR(0, 4), m_handle, at.x, -(at.y + at.high), at.x + at.wide, -at.y);
    }
}

bool Window::hasKeys() const
{
    int caret[6] = {};

    return !_swix(Wimp_GetCaretPosition, _IN(1), caret) && caret[0] == m_handle;
}

void Window::takeKeys(int icon)
{
    constexpr int kInvisible = 1 << 25;
    if (icon >= 0)
    {
        _swix(Wimp_SetCaretPosition, _INR(0, 5), m_handle, icon, 0, 0, -1, int(text(icon).size()));
    }
    else
    {
        _swix(Wimp_SetCaretPosition, _INR(0, 5), m_handle, -1, 0, 0, kInvisible | 40, -1);
    }
}

void Window::scrollTo(int y, int high)
{
    int state[9] = { m_handle };

    if (_swix(Wimp_GetWindowState, _IN(1), state))
    {
        return;
    }

    const int seen = state[4] - state[2];
    const int from = -state[6];
    if (y < from)
    {
        state[6] = -y;
    }
    else if (y + high > from + seen)
    {
        state[6] = -(y + high - seen);
    }
    else
    {
        return;
    }

    reopen(state);
}

bool Window::within(const Window* other) const
{
    return this == other || (m_style.inside && m_style.inside->within(other));
}

void Window::redraw()
{
    int block[11] = { m_handle };
    int more = 0;
    for (auto* error = _swix(Wimp_RedrawWindow, _IN(1) | _OUT(0), block, &more); !error && more;
         error = _swix(Wimp_GetRectangle, _IN(1) | _OUT(0), block, &more))
    {
        const int left = block[1] - block[5];
        const int top = block[4] - block[6];

        draw({ block[7] - left, top - block[10], block[9] - block[7], block[10] - block[8] });
    }
}

void Window::clickedAt(int x, int y, int button, int icon)
{
    int state[9] = { m_handle };

    if (_swix(Wimp_GetWindowState, _IN(1), state))
    {
        return;
    }

    const auto known = icon >= 0 && std::size_t(icon) < m_icons.size();
    if (known && m_icons[std::size_t(icon)]->look == Look::Group)
    {
        icon = -1;
    }

    clicked(icon, button, x - (state[1] - state[5]), state[4] - state[6] - y);
}

bool Window::keyed(int code, int icon)
{
    const bool field = icon >= 0 && std::size_t(icon) < m_icons.size();
    const bool letter = (code >= ' ' && code < 0x100) || code == 8 || code == 21; // and those that rub out
    if (field && (letter || code == 0x18b || code == 0x19b || code == 0x1ab))
    {
        typed(icon);
        return true;
    }

    return key(code) || (m_style.inside && m_style.inside->key(code));
}

void Window::corner(int icon, int* x, int* y) const
{
    int state[9] = { m_handle };

    _swix(Wimp_GetWindowState, _IN(1), state);

    const Box& at = m_icons[std::size_t(icon)]->at;

    *x = state[1] - state[5] + at.x + at.wide;
    *y = state[4] - state[6] - at.y;
}

void Window::write(const Box& at, const std::string& text, bool chosen, int colour)
{
    const unsigned how =
        kText | kElsewhere | kCentred | (chosen ? kFilled | kBlack : unsigned(colour) << 24) | (chosen ? kChosen : 0);
    const int icon[8] =
    {
        at.x, -(at.y + at.high), at.x + at.wide, -at.y, int(how), pointer(text.c_str()), -1, int(text.size()) + 1
    };

    _swix(Wimp_PlotIcon, _IN(1), icon);
}

void Window::picture(const Box& at, void* area, void* sprite)
{
    const int icon[8] =
    {
        at.x, -(at.y + at.high), at.x + at.wide, -at.y, int(kSprite | kElsewhere | kMiddle | kCentred), pointer(sprite),
        pointer(area), 0
    };

    _swix(Wimp_PlotIcon, _IN(1), icon);
}

void Window::block(const Box& at, int colour)
{
    const int icon[8] =
    {
        at.x, -(at.y + at.high), at.x + at.wide, -at.y, int(kText | kElsewhere | kFilled | unsigned(colour) << 28),
        pointer(""), -1, 1
    };

    _swix(Wimp_PlotIcon, _IN(1), icon);
}

} // namespace updraft::riscos
