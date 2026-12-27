#include "updraft/desk/KeptTilesEncoder.h"

#include "Index.h"
#include "MoveFinder.h"
#include "Plan.h"
#include "Shelf.h"
#include "TileGrid.h"
#include "TilePack.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/Pixels.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <numeric>

namespace updraft::desk
{

namespace
{

constexpr auto kStayed = std::chrono::milliseconds(500); // shorter than this on the screen: not worth keeping
constexpr std::size_t kWorthLooking = 6;                 // changed tiles, before a move is looked for

}

struct KeptTilesEncoder::State
{
    std::shared_ptr<Picture> last;        // what the other side shows
    std::vector<Clock::time_point> since; // when each tile of it came
    TilePack pack;
    Shelf shelf;
    Index index;
    Counts counts;
    std::vector<MoveFinder::Move> moves; // of the picture before: whoever scrolls goes on the same way

    // Takes out of `tiles` what the other side has on its shelf.
    void findKept(const Image& now, const TileGrid& g, std::vector<std::uint32_t>* tiles, Plan* plan)
    {
        const auto matches = [&](std::uint32_t i)
        {
            const Rect t = g.tile(i);

            if (!TileGrid::whole(t))
            {
                return false;
            }

            const auto slot = index.find(Index::hash(now, t));

            if (!slot || !shelf.holds(*slot, now, t))
            {
                return false;
            }

            plan->kept.emplace_back(std::uint16_t(i), std::uint16_t(*slot));
            return true;
        };

        std::erase_if(*tiles, matches);
    }

    void findMoved(const Image& now, const TileGrid& g, std::vector<std::uint32_t>* tiles, Plan* plan)
    {
        if (tiles->size() < kWorthLooking)
        {
            return;
        }

        const std::size_t before = tiles->size();
        copyBy(moves, now, g, tiles, plan);

        if (tiles->size() <= before / 2)
        {
            return;
        }

        std::vector<MoveFinder::Move> found = MoveFinder::find(now, *last, g, *tiles);
        found.resize(std::min(found.size(), MoveFinder::kMoves - plan->moved.size()));
        copyBy(found, now, g, tiles, plan);
        moves.clear();

        for (const Plan::Moved& m : plan->moved)
        {
            moves.emplace_back(m.dx, m.dy);
        }
    }

    void copyBy(const std::vector<MoveFinder::Move>& by, const Image& now, const TileGrid& g,
                std::vector<std::uint32_t>* tiles, Plan* plan) const
    {
        for (const auto& [dx, dy] : by)
        {
            Plan::Moved m
            {
                std::int16_t(dx),
                std::int16_t(dy),
                {}
            };

            const auto matches = [&](std::uint32_t i)
            {
                const Rect t = g.tile(i);
                if (!Plan::inside(g, i, m) || !TileGrid::same(now, t, *last, t.x + dx, t.y + dy))
                {
                    return false;
                }

                m.tiles.push_back(std::uint16_t(i));
                return true;
            };

            std::erase_if(*tiles, matches);

            if (!m.tiles.empty())
            {
                plan->moved.push_back(std::move(m));
            }
        }
    }

    // What was on the screen for a while and is about to go.
    void shelve(const TileGrid& g, const std::vector<std::uint32_t>& tiles, Clock::time_point at, Plan* plan)
    {
        for (const std::uint32_t i : tiles)
        {
            const Rect t = g.tile(i);

            const bool stayed = at - std::exchange(since[i], at) >= kStayed;
            if (!stayed || !TileGrid::whole(t))
            {
                continue;
            }

            const std::uint64_t h = Index::hash(*last, t);

            if (index.find(h))
            {
                continue;
            }

            const std::size_t slot = index.add(h);
            shelf.put(slot, *last, t);
            plan->leaving.emplace_back(std::uint16_t(i), std::uint16_t(slot));
        }
    }

    void reset(int width, int height, std::size_t tiles)
    {
        last = std::make_shared<Picture>(width, height);
        since.assign(tiles, {});
        shelf.clear();
        index.clear();
        moves.clear();
    }

    static bool write(const Plan& plan, std::string* out)
    {
        const std::string text = plan.text();
        std::string packed(ZSTD_compressBound(text.size()), '\0');
        const std::size_t size = ZSTD_compress(packed.data(), packed.size(), text.data(), text.size(), 3);

        if (ZSTD_isError(size))
        {
            return false;
        }

        for (int i = 0; i < 4; ++i)
        {
            *out += char(size >> (8 * i));
        }

        out->append(packed, 0, size);
        return true;
    }
};

KeptTilesEncoder::KeptTilesEncoder()
    : d(std::make_unique<State>())
{}

KeptTilesEncoder::~KeptTilesEncoder() = default;

KeptTilesEncoder::Counts KeptTilesEncoder::last() const
{
    return d->counts;
}

std::optional<Packet> KeptTilesEncoder::encode(const Frame& f, bool key, std::string* err)
{
    const Image& now = *f.image;

    Packet p
    {
        Codec::KeptTiles,
        key,
        now.width(),
        now.height(),
        {}
    };

    if (!Codecs::validSize(p.width, p.height) || !now.pixels())
    {
        *err = "the picture cannot be read";
        return std::nullopt;
    }

    const TileGrid g
    {
        p.width,
        p.height
    };

    p.key = key || !d->last || d->last->width() != p.width || d->last->height() != p.height;

    if (p.key)
    {
        d->reset(p.width, p.height, g.count());
    }

    std::vector<std::uint32_t> tiles(p.key ? g.count() : 0);

    if (p.key)
    {
        std::iota(tiles.begin(), tiles.end(), 0u);
    }
    else
    {
        tiles = g.changed(f, *d->last);
    }

    if (tiles.empty())
    {
        return p;
    }

    Plan plan;
    const std::vector<std::uint32_t> all = tiles;

    if (p.key)
    {
        std::fill(d->since.begin(), d->since.end(), f.captured);
    }
    else
    {
        d->findKept(now, g, &tiles, &plan);
        d->findMoved(now, g, &tiles, &plan);
        d->shelve(g, all, f.captured, &plan);
    }

    d->counts = { tiles.size(), 0, plan.kept.size() };
    d->counts.copied = all.size() - tiles.size() - plan.kept.size();

    for (const std::uint32_t i : all)
    {
        Pixels::copy(now.pixels(), now.stride(), d->last.get(), g.tile(i));
    }

    if (State::write(plan, &p.data) && (tiles.empty() || d->pack.pack(now, d->last.get(), tiles, &p.data)))
    {
        return p;
    }

    *err = "cannot compress the picture";
    d->last.reset();
    return std::nullopt;
}

} // namespace updraft::desk
