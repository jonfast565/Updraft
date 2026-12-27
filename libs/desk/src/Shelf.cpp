#include "Shelf.h"

#include <cstring>

namespace updraft::desk
{

void Shelf::put(std::size_t slot, const Picture& from, const Rect& t)
{
    if (m_slots.size() <= slot)
    {
        m_slots.resize(slot + 1);
    }

    if (!m_slots[slot])
    {
        m_slots[slot] = std::make_unique<std::uint8_t[]>(kSlotBytes);
    }

    for (int y = 0; y < t.height; ++y)
    {
        std::memcpy(m_slots[slot].get() + std::size_t(y) * kRow,
                    from.pixels() + std::ptrdiff_t(t.y + y) * from.stride() + t.x * 4, kRow);
    }
}

bool Shelf::holds(std::size_t slot, const Image& now, const Rect& t) const
{
    for (int y = 0; y < t.height; ++y)
    {
        if (std::memcmp(m_slots[slot].get() + std::size_t(y) * kRow,
                        now.pixels() + std::ptrdiff_t(t.y + y) * now.stride() + t.x * 4, kRow) != 0)
        {
            return false;
        }
    }

    return true;
}

} // namespace updraft::desk
