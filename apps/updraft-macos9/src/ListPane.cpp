#include "ListPane.h"

#include "Ink.h"
#include "MacSystem.h"

#include <algorithm>

#include <Quickdraw.h>

namespace updraft::macos9
{

using namespace platinum;

ListPane::ListPane(WindowPtr window, ControlHandle inside)
    : m_bar(window, inside,
            [this]
            {
                drawRows();
            })
{}

void ListPane::place(const Rect& frame)
{
    if (EqualRect(&m_frame, &frame))
    {
        return;
    }

    m_frame = frame;
    m_bar.place(frame);

    const int at = m_bar.value();

    m_bar.range(int(m_rows.size()), visible());
    m_bar.scrollTo(m_chosen < 0 ? at : std::clamp(at, std::max(0, m_chosen - visible() + 1), m_chosen));
}

void ListPane::fill(const std::vector<legacy::Contents::Column>& columns, std::vector<legacy::Contents::Row> rows,
                    int chosen, bool choose)
{
    m_columns = columns;
    m_rows = std::move(rows);
    m_chosen = chosen;
    m_choose = choose;
    m_bar.range(int(m_rows.size()), visible());

    if (chosen >= visible())
    {
        m_bar.scrollTo(chosen - visible() + 1);
    }
}

void ListPane::change(std::vector<legacy::Contents::Row> rows, int chosen)
{
    m_rows = std::move(rows);
    m_chosen = chosen;

    if (chosen >= 0)
    {
        m_bar.scrollTo(std::clamp(m_bar.value(), std::max(0, chosen - visible() + 1), chosen));
    }
}

void ListPane::draw(bool active) const
{
    const Rect inside =
    {
        short(m_frame.top + 1), short(m_frame.left + 1), short(m_frame.bottom - 1),
        short(m_frame.right - ScrollBar::kWidth)
    };

    DrawThemeListBoxFrame(&inside, active ? kActive : kInactive);
    drawHeadings(active);
    drawRows();
}

void ListPane::drawHeadings(bool active) const
{
    const ButtonLook look =
    {
        active ? kActive : kInactive,
        0,
        0
    };

    const int width = m_frame.right - ScrollBar::kWidth - m_frame.left - 1;
    int left = m_frame.left + 1;
    int share = 0;
    for (const legacy::Contents::Column& c : m_columns)
    {
        share += c.percent;

        const int right = m_frame.left + 1 + width * share / 100;
        const Rect heading = { short(m_frame.top + 1), short(left), short(m_frame.top + kRow), short(right) };

        DrawThemeButton(&heading, kBevelButton, &look, nullptr, nullptr, nullptr, 0);
        Ink::text(c.title, left + 6, m_frame.top + kRow - 5, right - left - 10);
        left = right;
    }
}

void ListPane::drawRow(int index) const
{
    const int top = m_frame.top + kRow * (index - m_bar.value() + 1);
    const int width = m_frame.right - ScrollBar::kWidth - m_frame.left - 1;

    const Rect line =
    {
        short(top), short(m_frame.left + 1), short(top + kRow), short(m_frame.right - ScrollBar::kWidth)
    };

    const bool chosen = index == m_chosen;

    Ink::use(Ink::paper(chosen));
    PaintRect(&line);

    if (index >= int(m_rows.size()))
    {
        return;
    }

    int share = 0;
    for (std::size_t i = 0; i < m_columns.size(); ++i)
    {
        const int left = m_frame.left + 1 + width * share / 100;
        const int picture = i == 0 && m_picture ? 20 : 0;

        if (picture)
        {
            m_picture(index, { short(top + 1), short(left + 4) }, chosen);
        }

        Ink::text(m_rows[std::size_t(index)][i], left + 6 + picture, top + kRow - 5,
                  width * m_columns[i].percent / 100 - 10 - picture);
        share += m_columns[i].percent;
    }

    if (!MacSystem::color() && chosen)
    {
        InvertRect(&line);
    }
}

void ListPane::drawRows() const
{
    const Rect rest =
    {
        short(m_frame.top + kRow), short(m_frame.left + 1), short(m_frame.bottom - 1),
        short(m_frame.right - ScrollBar::kWidth)
    };

    RgnHandle before = NewRgn();

    GetClip(before);

    Rect clip = rest;

    ClipRect(&clip);

    for (int i = m_bar.value(); i <= m_bar.value() + visible(); ++i)
    {
        drawRow(i);
    }

    SetClip(before);
    DisposeRgn(before);
    Ink::use(Ink::kBlack);
}

void ListPane::click(Point at)
{
    const int row = (at.v - m_frame.top) / kRow - 1 + m_bar.value();

    if (!m_choose || at.v < m_frame.top + kRow || row >= int(m_rows.size()))
    {
        return;
    }

    m_chosen = row;
    drawRows();
}

int ListPane::heading(Point at) const
{
    if (at.v >= m_frame.top + kRow)
    {
        return -1;
    }

    const int width = m_frame.right - ScrollBar::kWidth - m_frame.left - 1;
    int share = 0;
    for (std::size_t i = 0; i < m_columns.size(); ++i)
    {
        if (at.h - m_frame.left - 1 < width * (share += m_columns[i].percent) / 100)
        {
            return int(i);
        }
    }

    return -1;
}

void ListPane::choose(int row)
{
    m_chosen = m_rows.empty() ? -1 : std::clamp(row, 0, int(m_rows.size()) - 1);

    if (m_chosen >= 0)
    {
        m_bar.scrollTo(std::clamp(m_bar.value(), m_chosen - visible() + 1, m_chosen));
    }

    drawRows();
}

// The chosen row, or what is shown when there is nothing to choose.
void ListPane::move(int by)
{
    if (m_choose)
    {
        return choose(m_chosen < 0 ? 0 : m_chosen + by);
    }

    m_bar.scrollTo(m_bar.value() + by);
    drawRows();
}

} // namespace updraft::macos9
