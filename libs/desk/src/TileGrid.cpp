#include "TileGrid.h"

#include <algorithm>
#include <cstring>

namespace updraft::desk
{

Rect TileGrid::tile(std::uint32_t i) const
{
    const int x = int(i % std::uint32_t(across())) * kTile;
    const int y = int(i / std::uint32_t(across())) * kTile;

    return { x, y, std::min(kTile, width - x), std::min(kTile, height - y) };
}

std::size_t TileGrid::bytes(const std::vector<std::uint32_t>& tiles, std::size_t from, std::size_t to) const
{
    std::size_t n = 0;

    for (std::size_t i = from; i < to; ++i)
    {
        n += std::size_t(tile(tiles[i]).width) * std::size_t(tile(tiles[i]).height) * 3;
    }

    return n;
}

std::vector<std::uint32_t> TileGrid::changed(const Frame& f, const Picture& last) const
{
    std::vector<char> look(count(), f.dirty.empty() ? 1 : 0);

    for (const Rect& r : f.dirty)
    {
        mark(r.clipped(width, height), &look);
    }

    std::vector<std::uint32_t> out;

    for (std::uint32_t i = 0; i < count(); ++i)
    {
        const Rect rect = tile(i);
        if (look[i] && !same(*f.image, rect, last, rect.x, rect.y))
        {
            out.push_back(i);
        }
    }

    return out;
}

void TileGrid::mark(const Rect& rect, std::vector<char>* tiles) const
{
    if (rect.empty())
    {
        return;
    }

    for (int y = rect.y / kTile; y <= (rect.y + rect.height - 1) / kTile; ++y)
    {
        for (int x = rect.x / kTile; x <= (rect.x + rect.width - 1) / kTile; ++x)
        {
            (*tiles)[std::size_t(y) * std::size_t(across()) + std::size_t(x)] = 1;
        }
    }
}

bool TileGrid::same(const Image& a, const Rect& at, const Image& b, int bx, int by)
{
    for (int y = 0; y < at.height; ++y)
    {
        const std::uint8_t* p = a.pixels() + std::ptrdiff_t(at.y + y) * a.stride() + at.x * 4;
        const std::uint8_t* q = b.pixels() + std::ptrdiff_t(by + y) * b.stride() + bx * 4;
        if (std::memcmp(p, q, std::size_t(at.width) * 4) != 0)
        {
            return false;
        }
    }

    return true;
}

} // namespace updraft::desk
