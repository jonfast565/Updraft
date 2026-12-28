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
    std::string text;

    put(&text, moved.size());

    for (const Moved& m : moved)
    {
        put(&text, std::uint16_t(m.dx));
        put(&text, std::uint16_t(m.dy));
        put(&text, m.tiles.size());
        steps(&text, m.tiles);
    }

    for (const Pairs* p : { &kept, &leaving })
    {
        put(&text, p->size());

        std::vector<std::uint16_t> tiles;
        std::vector<std::uint16_t> slots;

        for (const auto& [tile, slot] : *p)
        {
            tiles.push_back(tile);
            slots.push_back(slot);
        }

        steps(&text, tiles);
        steps(&text, slots);
    }

    return text;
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
        Moved moved;

        if (!readMoved(&s, g, &moved))
        {
            return false;
        }

        out->moved.push_back(std::move(moved));
    }

    return readPairs(&s, g, &out->kept) && readPairs(&s, g, &out->leaving) && s.empty();
}

bool Plan::readMoved(std::string_view* s, const TileGrid& g, Moved* out)
{
    out->dx = std::int16_t(take(s));
    out->dy = std::int16_t(take(s));

    const std::size_t count = take(s);
    if (!read(s, count, &out->tiles))
    {
        return false;
    }

    for (const std::uint16_t tile : out->tiles)
    {
        if (!inside(g, tile, *out))
        {
            return false;
        }
    }

    return true;
}

bool Plan::readPairs(std::string_view* s, const TileGrid& g, Pairs* out)
{
    std::vector<std::uint16_t> tiles;
    std::vector<std::uint16_t> slots;
    const std::size_t count = take(s);

    if (!read(s, count, &tiles) || !read(s, count, &slots))
    {
        return false;
    }

    for (std::size_t i = 0; i < count; ++i)
    {
        if (tiles[i] >= g.count() || !TileGrid::whole(g.tile(tiles[i])) || slots[i] >= Index::kSlots)
        {
            return false;
        }

        out->emplace_back(tiles[i], slots[i]);
    }

    return true;
}

bool Plan::inside(const TileGrid& g, std::uint32_t tile, const Moved& m)
{
    if (tile >= g.count())
    {
        return false;
    }

    const Rect rect = g.tile(tile);
    const int x = rect.x + m.dx;
    const int y = rect.y + m.dy;

    return x >= 0 && y >= 0 && x + rect.width <= g.width && y + rect.height <= g.height;
}

std::uint16_t Plan::take(std::string_view* s)
{
    if (s->size() < 2)
    {
        *s = {};

        return 0xFFFF;
    }

    const auto result = std::uint16_t(static_cast<unsigned char>((*s)[0]) | static_cast<unsigned char>((*s)[1]) << 8);

    s->remove_prefix(2);
    return result;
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
