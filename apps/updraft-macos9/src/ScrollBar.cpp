#include "ScrollBar.h"

#include <algorithm>

namespace updraft::macos9
{

using namespace platinum;

ScrollBar::ScrollBar(WindowPtr window, ControlHandle inside, std::function<void()> moved)
    : m_moved(std::move(moved))
{
    const Rect rect = { 0, 0, 100, kWidth };
    const unsigned char none[] = { 0 };

    m_bar = platinum::control(window, rect, none, 0, 0, kLiveScrollBar, long(this));
    EmbedControl(m_bar, inside);
}

void ScrollBar::place(const Rect& beside)
{
    MoveControl(m_bar, short(beside.right - kWidth), beside.top);
    SizeControl(m_bar, kWidth, short(beside.bottom - beside.top));
}

void ScrollBar::range(int all, int shown)
{
    m_shown = std::max(1, shown);
    m_drawn = 0;
    SetControlValue(m_bar, 0);
    SetControlMaximum(m_bar, short(std::max(0, all - shown)));
}

bool ScrollBar::scrollTo(int to)
{
    const int now = std::clamp<int>(to, 0, GetControlMaximum(m_bar));

    if (now == m_drawn)
    {
        return false;
    }

    m_drawn = now;
    SetControlValue(m_bar, short(now));
    return true;
}

void ScrollBar::follow(ControlHandle bar, short part)
{
    auto* self = reinterpret_cast<ScrollBar*>(GetControlReference(bar));
    const int page = std::max(1, self->m_shown - 1);
    const int at = self->m_drawn;
    const int to = part == kUpPart         ? at - 1
                   : part == kDownPart     ? at + 1
                   : part == kPageUpPart   ? at - page
                   : part == kPageDownPart ? at + page
                                           : self->value();
    if (part != 0 && self->scrollTo(to))
    {
        self->m_moved();
    }
}

void ScrollBar::click(Point at, short modifiers)
{
    static const ControlActionUPP action = NewControlActionUPP(&ScrollBar::pressed);

    HandleControlClick(m_bar, at, modifiers, action);
}

} // namespace updraft::macos9
