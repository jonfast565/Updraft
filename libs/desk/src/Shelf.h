// +--------------------------------------------------------------------------------------------------+
// | File:        Shelf.h                                                                             |
// | Description: The places for tiles that left the screen.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TileGrid.h"

#include <cstring>

namespace updraft::desk
{

// The places for tiles that left the screen. Made as they are needed.
class Shelf
{
    static constexpr std::size_t kSlotBytes = std::size_t(TileGrid::kTile) * TileGrid::kTile * 4;

public:
    void put(std::size_t slot, const Picture& from, const Rect& t);

    bool has(std::size_t slot) const { return slot < m_slots.size() && m_slots[slot]; }

    void take(std::size_t slot, Picture* to, const Rect& t) const
    {
        for (int y = 0; y < t.height; ++y)
        {
            std::memcpy(to->data() + std::ptrdiff_t(t.y + y) * to->stride() + t.x * 4,
                        m_slots[slot].get() + std::size_t(y) * kRow, kRow);
        }
    }

    bool holds(std::size_t slot, const Image& now, const Rect& t) const;

    void clear() { m_slots.clear(); }

private:
    static constexpr std::size_t kRow = std::size_t(TileGrid::kTile) * 4;
    std::vector<std::unique_ptr<std::uint8_t[]>> m_slots;
};

} // namespace updraft::desk
