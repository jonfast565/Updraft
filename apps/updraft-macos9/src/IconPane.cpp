#include "IconPane.h"

#include "Ink.h"
#include "MacSystem.h"
#include "updraft/legacy/Shelf.h"

#include <algorithm>

namespace updraft::macos9
{

using namespace platinum;

IconPane::IconPane(WindowPtr window, ControlHandle inside, Picture picture)
    : m_bar(window, inside,
            [this]
            {
                drawItems();
            }),
      m_picture(std::move(picture))
{}

void IconPane::place(const Rect& frame)
{
    m_frame = frame;
    m_bar.place(frame);
}

void IconPane::fill(std::vector<Item> items, int chosen)
{
    m_items = std::move(items);
    m_chosen = chosen;
    m_bar.range((int(m_items.size()) + columns() - 1) / columns(), rows());

    if (chosen >= 0)
    {
        m_bar.scrollTo(chosen / columns() - rows() + 1);
    }
}

Rect IconPane::inside() const
{
    return
    {
        short(m_frame.top + 1), short(m_frame.left + 1), short(m_frame.bottom - 1),
        short(m_frame.right - ScrollBar::kWidth)
    };
}

void IconPane::draw(bool active) const
{
    const Rect r = inside();
    DrawThemeListBoxFrame(&r, active ? kActive : kInactive);
    drawItems();
}

void IconPane::drawItem(int index) const
{
    const int row = index / columns() - m_bar.value(), left = m_frame.left + 1 + index % columns() * kWide,
              top = m_frame.top + 2 + row * kHigh;
    const Item& item = m_items[std::size_t(index)];
    m_picture(index, { short(top + 1), short(left + (kWide - kIcon) / 2) });
    const std::vector<std::string> lines = item.state.empty()
                                               ? legacy::Shelf::wrapped(item.name,
                                                                        [](const std::string& s)
                                                                        {
                                                                            return Ink::width(s) <= kWide - 8;
                                                                        })
                                               : std::vector{ item.name };
    const int first = top + kIcon + kLine;

    if (!item.state.empty())
    {
        Ink::text(item.state, left + 4, first + kLine, kWide - 8, true);
    }

    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        drawName(lines[i], left, first + int(i) * kLine, index == m_chosen);
    }
}

void IconPane::drawName(const std::string& name, int left, int baseline, bool chosen) const
{
    const int wide = Ink::text(name, left + 4, baseline, kWide - 8, true);

    if (!chosen)
    {
        return;
    }

    const Rect label =
    {
        short(baseline - kLine + 2), short(left + (kWide - wide) / 2 - 3), short(baseline + 3),
        short(left + (kWide + wide) / 2 + 3)
    };

    if (!MacSystem::color())
    {
        return InvertRect(&label);
    }

    Ink::use(Ink::paper(true));
    PaintRect(&label);
    Ink::text(name, left + 4, baseline, kWide - 8, true);
}

void IconPane::drawItems() const
{
    Rect r = inside();
    const RgnHandle before = NewRgn();
    GetClip(before);
    ClipRect(&r);
    Ink::use(Ink::kWhite);
    PaintRect(&r);

    const int first = m_bar.value() * columns(), end = std::min(int(m_items.size()), first + page() + columns());
    for (int i = first; i < end; ++i)
    {
        drawItem(i);
    }

    SetClip(before);
    DisposeRgn(before);
    Ink::use(Ink::kBlack);
}

void IconPane::click(Point at)
{
    const int column = (at.h - m_frame.left - 1) / kWide,
              index = ((at.v - m_frame.top - 2) / kHigh + m_bar.value()) * columns() + column;
    m_chosen = column < columns() && index < int(m_items.size()) ? index : -1;
    drawItems();
}

void IconPane::choose(int index)
{
    m_chosen = m_items.empty() ? -1 : std::clamp(index, 0, int(m_items.size()) - 1);

    if (m_chosen >= 0)
    {
        m_bar.scrollTo(std::clamp(m_bar.value(), m_chosen / columns() - rows() + 1, m_chosen / columns()));
    }

    drawItems();
}

void IconPane::move(int by)
{
    if (m_chosen < 0)
    {
        return choose(0);
    }

    if (m_chosen + by >= 0 && m_chosen + by < int(m_items.size()))
    {
        choose(m_chosen + by);
    }
}

} // namespace updraft::macos9
