#include "Probes.h"

#include "MoveFinderRow.h"
#include "Roll.h"
#include "updraft/desk/Rect.h"

#include <cstring>
#include <utility>

namespace updraft::desk
{

void Probes::add(const Image& now, const Rect& tile)
{
    static constexpr int rows[] = { 32, 20, 44, 8, 56 };
    int found = 0;
    for (const int y : rows)
    {
        if (found < 2 && addFrom(now, tile.x, tile.y + y))
        {
            ++found;
        }
    }
}

bool Probes::addFrom(const Image& now, int x, int y)
{
    static constexpr int columns[] = { 8, 16, 0 };
    const MoveFinderRow row = MoveFinderRow::of(now, y);
    for (const int column : columns)
    {
        if (edges(row, x + column) < 8)
        {
            continue;
        }

        put(Roll::of(row, x + column), { x + column, y });
        return true;
    }

    return false;
}

const std::pair<int, int>* Probes::at(std::uint64_t h) const
{
    if (!m_maybe[h >> 48])
    {
        return nullptr;
    }

    const auto it = m_places.find(h);

    return it == m_places.end() ? nullptr : &it->second;
}

int Probes::edges(const MoveFinderRow& r, int x)
{
    int n = 0;

    for (int i = 1; i < Roll::kRun; ++i)
    {
        n += r[x + i] != r[x + i - 1];
    }

    return n;
}

} // namespace updraft::desk
