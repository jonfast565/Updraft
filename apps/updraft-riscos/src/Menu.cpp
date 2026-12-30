#include "Menu.h"

#include "Desktop.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace updraft::riscos
{

namespace
{

constexpr int kRow = 44;
constexpr int kGap = 24; // of a dotted line
constexpr int kHead = 7; // words before the items
constexpr int kEach = 6; // words of an item

} // namespace

Menu::Menu(std::string title, std::vector<Item> items)
    : m_title(std::move(title)),
      m_items(std::move(items)),
      m_block(std::size_t(kHead + kEach * std::max<std::size_t>(m_items.size(), 1)))
{
    constexpr int kTitleElsewhere = 1 << 8;    // of the first item
    constexpr int kTextElsewhere = 0x07000121; // black, filled, text
    constexpr int kShaded = 1 << 22;
    constexpr unsigned char kColours[4] = { 7, 2, 7, 0 };
    int wide = Desktop::width(m_title);

    m_block[0] = int(reinterpret_cast<std::intptr_t>(m_title.c_str()));
    m_block[1] = -1;
    m_block[2] = int(m_title.size()) + 1;
    std::memcpy(&m_block[3], kColours, sizeof kColours);

    for (std::size_t i = 0; i < m_items.size(); ++i)
    {
        const Item& item = m_items[i];
        int* at = &m_block[std::size_t(kHead) + i * kEach];

        at[0] = (item.ticked ? 1 : 0) | (item.line ? 2 : 0) | (i == 0 ? kTitleElsewhere : 0) |
                (i + 1 == m_items.size() ? 0x80 : 0);
        at[1] = item.more ? int(reinterpret_cast<std::intptr_t>(item.more->block())) : -1;
        at[2] = kTextElsewhere | (item.can ? 0 : kShaded);
        at[3] = int(reinterpret_cast<std::intptr_t>(item.text.c_str()));
        at[4] = -1;
        at[5] = int(item.text.size()) + 1;

        wide = std::max(wide, Desktop::width(item.text));
    }

    m_block[4] = wide + 24;
    m_block[5] = kRow;
    m_block[6] = 0;
}

int Menu::high() const
{
    int out = 0;

    for (const Item& item : m_items)
    {
        out += kRow + (item.line ? kGap : 0);
    }

    return out;
}

void Menu::choose(const int* path) const
{
    if (path[0] < 0 || std::size_t(path[0]) >= m_items.size())
    {
        return;
    }

    const Item item = m_items[std::size_t(path[0])]; // what it does may make a new menu
    if (item.more)
    {
        item.more->choose(path + 1);
    }
    else if (item.act && item.can)
    {
        item.act();
    }
}

} // namespace updraft::riscos
