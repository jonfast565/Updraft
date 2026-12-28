#include "Index.h"

#include "updraft/desk/Image.h"
#include "updraft/desk/Rect.h"

#include <cstddef>
#include <cstring>
#include <iterator>
#include <optional>

namespace updraft::desk
{

std::uint64_t Index::hash(const Image& i, const Rect& t)
{
    std::uint64_t h = 0xCBF29CE484222325ull;

    for (int y = 0; y < t.height; ++y)
    {
        const std::uint8_t* p = i.pixels() + std::ptrdiff_t(t.y + y) * i.stride() + t.x * 4;
        for (int x = 0; x < t.width / 2; ++x, p += 8)
        {
            std::uint64_t two;

            std::memcpy(&two, p, 8);
            h = (h ^ two) * 0x9FB21C651E98DF25ull;
            h ^= h >> 32;
        }
    }

    return h;
}

std::optional<std::size_t> Index::find(std::uint64_t h)
{
    const auto it = m_places.find(h);

    if (it == m_places.end())
    {
        return std::nullopt;
    }

    m_order.splice(m_order.end(), m_order, it->second);
    return it->second->slot;
}

std::size_t Index::add(std::uint64_t h)
{
    std::size_t slot = m_order.size();

    if (slot >= kSlots)
    {
        slot = m_order.front().slot;
        m_places.erase(m_order.front().hash);
        m_order.pop_front();
    }

    m_order.push_back({ h, slot });
    m_places[h] = std::prev(m_order.end());
    return slot;
}

} // namespace updraft::desk
