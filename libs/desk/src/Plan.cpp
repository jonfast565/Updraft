#include "Plan.h"

#include "Index.h"
#include "MoveFinder.h"
#include "TileGrid.h"

#include <cstring>
#include <string>
#include <string_view>

namespace updraft::desk
{

std::string Plan::text() const
{
    std::string s;
    put(&s, moved.size());

    for (const Moved& m : moved)
    {
        put(&s, std::uint16_t(m.dx));
        put(&s, std::uint16_t(m.dy));
        put(&s, m.tiles.size());
        steps(&s, m.tiles);
    }

    for (const Pairs* p : { &kept, &leaving })
    {
        put(&s, p->size());
        std::vector<std::uint16_t> tiles;
        std::vector<std::uint16_t> slots;

        for (const auto& [tile, slot] : *p)
        {
            tiles.push_back(tile);
            slots.push_back(slot);
        }

        steps(&s, tiles);
        steps(&s, slots);
    }

    return s;
}

bool Plan::read(std::string_view s, const TileGrid& g, Plan* out)
{
    std::size_t moves = take(&s);

    if (moves > MoveFinder::kMoves)
    {
        return false;
    }

    for (; moves > 0; --moves)
    {
        Moved m;
        m.dx = std::int16_t(take(&s));
        m.dy = std::int16_t(take(&s));

        if (!read(&s, take(&s), &m.tiles))
        {
            return false;
        }

        for (const std::uint16_t t : m.tiles)
        {
            if (!inside(g, t, m))
            {
                return false;
            }
        }

        out->moved.push_back(std::move(m));
    }

    for (Pairs* p : { &out->kept, &out->leaving })
    {
        std::vector<std::uint16_t> tiles;
        std::vector<std::uint16_t> slots;
        const std::size_t n = take(&s);

        if (!read(&s, n, &tiles) || !read(&s, n, &slots))
        {
            return false;
        }

        for (std::size_t i = 0; i < n; ++i)
        {
            if (tiles[i] >= g.count() || !TileGrid::whole(g.tile(tiles[i])) || slots[i] >= Index::kSlots)
            {
                return false;
            }

            p->emplace_back(tiles[i], slots[i]);
        }
    }

    return s.empty();
}

bool Plan::inside(const TileGrid& g, std::uint32_t tile, const Moved& m)
{
    if (tile >= g.count())
    {
        return false;
    }

    const Rect t = g.tile(tile);
    const int x = t.x + m.dx;
    const int y = t.y + m.dy;
    return x >= 0 && y >= 0 && x + t.width <= g.width && y + t.height <= g.height;
}

std::uint16_t Plan::take(std::string_view* s)
{
    if (s->size() < 2)
    {
        *s = {};
        return 0xFFFF;
    }

    const auto v = std::uint16_t(static_cast<unsigned char>((*s)[0]) | static_cast<unsigned char>((*s)[1]) << 8);
    s->remove_prefix(2);
    return v;
}

bool Plan::read(std::string_view* s, std::size_t n, std::vector<std::uint16_t>* out)
{
    if (s->size() / 2 < n)
    {
        return false;
    }

    std::uint16_t v = 0;
    for (std::size_t i = 0; i < n; ++i)
    {
        out->push_back(v = std::uint16_t(v + take(s)));
    }

    return true;
}

} // namespace updraft::desk
