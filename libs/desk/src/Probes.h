// +--------------------------------------------------------------------------------------------------+
// | File:        Probes.h                                                                            |
// | Description: Runs worth looking for: those in which something is drawn.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MoveFinderRow.h"
#include "updraft/desk/Rect.h"

#include <bitset>
#include <cstring>
#include <unordered_map>
#include <utility>

namespace updraft::desk
{

// Runs worth looking for: those in which something is drawn. A plain area is found everywhere.
class Probes
{
public:
    void add(const Image& now, const Rect& tile);

    bool empty() const { return m_places.empty(); }

    const std::pair<int, int>* at(std::uint64_t h) const;

private:
    bool addFrom(const Image& now, int x, int y); // the first good run of this row; false: it has none
    static int edges(const MoveFinderRow& r, int x);

    void put(std::uint64_t h, std::pair<int, int> at)
    {
        m_places.emplace(h, at);
        m_maybe.set(h >> 48);
    }

    std::unordered_map<std::uint64_t, std::pair<int, int>> m_places;
    std::bitset<65536> m_maybe;
};

} // namespace updraft::desk
