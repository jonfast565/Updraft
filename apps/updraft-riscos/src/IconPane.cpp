#include "IconPane.h"

#include "Desktop.h"

#include <algorithm>
#include <cstdint>

namespace updraft::riscos
{

IconPane::IconPane(Window& in, int wide)
    : Window({ "", wide - 40, 200, &in, true, 0 }),
      m_in(in),
      m_across(std::max(1, (wide - 40) / kWide))
{}

void IconPane::place(const Box& at)
{
    openIn(at);
    force();
}

void IconPane::fill(std::vector<Item> items, int chosen)
{
    m_items = std::move(items);
    m_chosen = chosen;
    size((int(m_items.size()) + m_across - 1) / m_across * kHigh);
    force();
}

void IconPane::choose(int index)
{
    for (const int i : { m_chosen, index })
    {
        if (i >= 0)
        {
            force(cell(i));
        }
    }

    m_chosen = index;

    if (index >= 0)
    {
        scrollTo(cell(index).y, kHigh);
    }
}

bool IconPane::move(int code)
{
    constexpr int kLeft = 0x18c;
    constexpr int kRight = 0x18d;
    constexpr int kDown = 0x18e;
    constexpr int kUp = 0x18f;
    const int step = code == kLeft ? -1 : code == kRight ? 1 : code == kDown ? m_across : code == kUp ? -m_across : 0;

    if (step == 0 || m_items.empty())
    {
        return step != 0;
    }

    const int index = std::clamp(m_chosen + step, 0, int(m_items.size()) - 1);

    choose(index);

    if (onChoose)
    {
        onChoose(index);
    }

    return true;
}

void IconPane::draw(const Box& part)
{
    constexpr int kPicture = 64;
    constexpr int kLine = 36;
    for (int i = 0; i < int(m_items.size()); ++i)
    {
        const Box at = cell(i);

        if (at.y + at.high < part.y || at.y > part.y + part.high)
        {
            continue;
        }

        const auto line = [&](const std::string& text, int y, bool chosen)
        {
            const std::string shown = Desktop::cut(text, kWide - 24);

            const int wide = Desktop::width(shown) + 16;
            const Box place =
            {
                at.x + (kWide - wide) / 2,
                at.y + y,
                wide,
                kLine
            };

            if (chosen)
            {
                block(place, 7);
            }

            write(place, shown, false, chosen ? 0 : 7);
        };

        onPicture(i, { at.x + (kWide - kPicture) / 2, at.y + 8, kPicture, kPicture });
        line(m_items[std::size_t(i)].name, 76, i == m_chosen);
        line(m_items[std::size_t(i)].below, 76 + kLine, false);
    }
}

void IconPane::clicked(int, int button, int x, int y)
{
    const int index = y / kHigh * m_across + x / kWide;

    if (button == kMenu)
    {
        return m_in.clickedAt(0, 0, kMenu, -1);
    }

    takeKeys();

    if (x / kWide >= m_across || index < 0 || std::size_t(index) >= m_items.size())
    {
        return;
    }

    choose(index);

    if (onChoose)
    {
        onChoose(index);
    }
}

} // namespace updraft::riscos
