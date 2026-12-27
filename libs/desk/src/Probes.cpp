#include "Probes.h"

#include "MoveFinderRow.h"
#include "Roll.h"
#include "updraft/desk/Rect.h"

#include <cstring>
#include <utility>

namespace updraft::desk
{

void Probes::add(const Image& now, const Rect& t)
{
    static constexpr int rows[] = { 32, 20, 44, 8, 56 };
    static constexpr int columns[] = { 8, 16, 0 };
    int found = 0;
    for (const int y : rows)
    {
        for (const int x : columns)
        {
            const MoveFinderRow row = MoveFinderRow::of(now, t.y + y);

            if (found == 2 || edges(row, t.x + x) < 8)
            {
                continue;
            }

            put(Roll::of(row, t.x + x), { t.x + x, t.y + y });
            ++found;
            break;
        }
    }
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
