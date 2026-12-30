#include "ListPane.h"

#include "Desktop.h"
#include "RiscSystem.h"

#include <algorithm>
#include <cstdint>

namespace updraft::riscos
{

ListPane::ListPane(Window& in, int wide)
    : Window({ "", wide - 40, 200, &in, true, 0 }),
      m_wide(wide - 40),
      m_in(in)
{
    for (int i = 0; i < kMostColumns; ++i)
    {
        m_heads.push_back(in.add(Look::Button, { 0, 0, 40, kHeading }));
        in.show(m_heads.back(), false);
    }
}

void ListPane::place(const Box& at)
{
    if (m_at == at && isOpen() == m_visible)
    {
        return;
    }

    m_at = at;
    headings();

    if (m_visible)
    {
        openIn({ at.x, at.y + kHeading, at.wide, at.high - kHeading });
        force();
    }
}

void ListPane::visible(bool on)
{
    m_visible = on;
    headings();

    if (!on)
    {
        close();
    }
}

void ListPane::headings()
{
    int x = m_at.x;
    for (std::size_t i = 0; i < m_heads.size(); ++i)
    {
        const bool there = i < m_columns.size() && m_columns[i].percent > 0;

        m_in.show(m_heads[i], m_visible && there);

        if (!there)
        {
            continue;
        }

        const int wide = i + 1 == m_columns.size() ? m_at.x + m_at.wide - x : m_wide * m_columns[i].percent / 100;

        m_in.move(m_heads[i], { x, m_at.y, wide, kHeading });
        m_in.text(m_heads[i], m_columns[i].title);
        x += wide;
    }
}

int ListPane::heading(int icon) const
{
    const auto found = std::ranges::find(m_heads, icon);

    return found == m_heads.end() ? -1 : int(found - m_heads.begin());
}

void ListPane::fill(const std::vector<Column>& columns, std::vector<Row> rows, int chosen)
{
    const bool resized = rows.size() != m_rows.size();
    const bool same = !resized && rows == m_rows && chosen == m_chosen;

    m_columns = columns;
    m_rows = std::move(rows);
    m_chosen = chosen;
    headings();

    if (resized)
    {
        size(int(m_rows.size()) * kRow);
    }

    if (!same)
    {
        force();
    }
}

void ListPane::choose(int row)
{
    if (row == m_chosen)
    {
        return;
    }

    for (const int r : { m_chosen, row })
    {
        force({ 0, r * kRow, m_wide, kRow });
    }

    m_chosen = row;

    if (row >= 0)
    {
        scrollTo(row * kRow, kRow);
    }
}

bool ListPane::move(int code)
{
    constexpr int kDown = 0x18e;
    constexpr int kUp = 0x18f;
    constexpr int kPageDown = 0x19e;
    constexpr int kPageUp = 0x19f;
    const int step = code == kDown       ? 1
                     : code == kUp       ? -1
                     : code == kPageDown ? std::max(1, page() / kRow - 1)
                     : code == kPageUp   ? -std::max(1, page() / kRow - 1)
                                         : 0;

    if (step == 0 || m_rows.empty())
    {
        return step != 0;
    }

    const int row = std::clamp(m_chosen + step, 0, int(m_rows.size()) - 1);

    choose(row);

    if (onChoose)
    {
        onChoose(row);
    }

    return true;
}

void ListPane::draw(const Box& part)
{
    constexpr int kSpace = 8;
    constexpr int kPicture = 36;
    const int first = std::max(0, part.y / kRow);
    const int last = std::min(int(m_rows.size()) - 1, (part.y + part.high) / kRow);
    for (int r = first; r <= last; ++r)
    {
        const bool chosen = r == m_chosen;
        int x = 0;

        if (chosen)
        {
            block({ 0, r * kRow, m_wide, kRow }, 7);
        }

        for (std::size_t c = 0; c < m_rows[std::size_t(r)].size() && c < m_columns.size(); ++c)
        {
            const int wide = m_wide * m_columns[c].percent / 100;
            const int left = c == 0 && onPicture ? kPicture : 0;

            if (left > 0)
            {
                onPicture(r, { x + 4, r * kRow + 4, 32, 32 });
            }

            write({ x + left, r * kRow, wide - left, kRow },
                  Desktop::cut(m_rows[std::size_t(r)][c], wide - left - 2 * kSpace), false, chosen ? 0 : 7);
            x += wide;
        }
    }
}

void ListPane::clicked(int, int button, int, int y)
{
    constexpr unsigned kTwice = 50;
    const int row = y / kRow;

    if (button == kMenu)
    {
        return m_in.clickedAt(0, 0, kMenu, -1);
    }

    takeKeys();

    if (row < 0 || std::size_t(row) >= m_rows.size())
    {
        return;
    }

    const bool twice = row == m_last && RiscSystem::ticks() - m_when < kTwice;

    m_last = twice ? -1 : row;
    m_when = RiscSystem::ticks();
    choose(row);

    if (onChoose)
    {
        onChoose(row);
    }

    if (twice && onOpen)
    {
        onOpen(row);
    }
}

} // namespace updraft::riscos
