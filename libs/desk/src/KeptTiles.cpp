#include "updraft/desk/KeptTiles.h"

#include "MoveFinder.h"
#include "TilePack.h"
#include "updraft/desk/Pixels.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <list>
#include <numeric>
#include <unordered_map>

namespace updraft::desk
{

namespace
{

constexpr std::size_t kSlots = 3072; // 48 MB on each side when all are in use
constexpr std::size_t kSlotBytes = std::size_t(TileGrid::kTile) * TileGrid::kTile * 4;
constexpr auto kStayed = std::chrono::milliseconds(500); // shorter than this on the screen: not worth keeping
constexpr std::size_t kWorthLooking = 6;                 // changed tiles, before a move is looked for

// The places for tiles that left the screen. Made as they are needed.
class Shelf
{
public:
    void put(std::size_t slot, const Picture& from, const Rect& t)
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

    bool has(std::size_t slot) const { return slot < m_slots.size() && m_slots[slot]; }

    void take(std::size_t slot, Picture* to, const Rect& t) const
    {
        for (int y = 0; y < t.height; ++y)
        {
            std::memcpy(to->data() + std::ptrdiff_t(t.y + y) * to->stride() + t.x * 4,
                        m_slots[slot].get() + std::size_t(y) * kRow, kRow);
        }
    }

    bool holds(std::size_t slot, const Image& now, const Rect& t) const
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

    void clear() { m_slots.clear(); }

private:
    static constexpr std::size_t kRow = std::size_t(TileGrid::kTile) * 4;
    std::vector<std::unique_ptr<std::uint8_t[]>> m_slots;
};

// Which tile is where, on the side that decides it. The one not used for the longest time makes room.
class Index
{
public:
    static std::uint64_t hash(const Image& i, const Rect& t)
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

    std::optional<std::size_t> find(std::uint64_t h)
    {
        const auto it = m_places.find(h);

        if (it == m_places.end())
        {
            return std::nullopt;
        }

        m_order.splice(m_order.end(), m_order, it->second);
        return it->second->slot;
    }

    std::size_t add(std::uint64_t h)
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

    void clear()
    {
        m_order.clear();
        m_places.clear();
    }

private:
    struct Entry
    {
        std::uint64_t hash;
        std::size_t slot;
    };

    std::list<Entry> m_order;
    std::unordered_map<std::uint64_t, std::list<Entry>::iterator> m_places;
};

// What a packet says besides new pixels. In this order: `kept` from the shelf, `moved` from the picture before, and `leaving` onto the
// shelf, from the picture before too. 16-bit numbers, little-endian.
struct Plan
{
    using Pairs = std::vector<std::pair<std::uint16_t, std::uint16_t>>; // tile, slot

    struct Moved
    {
        std::int16_t dx, dy;
        std::vector<std::uint16_t> tiles;
    };

    Pairs kept, leaving;
    std::vector<Moved> moved;

    std::string text() const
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
            std::vector<std::uint16_t> tiles, slots;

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

    static bool read(std::string_view s, const TileGrid& g, Plan* out)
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
            std::vector<std::uint16_t> tiles, slots;
            const std::size_t n = take(&s);

            if (!read(&s, n, &tiles) || !read(&s, n, &slots))
            {
                return false;
            }

            for (std::size_t i = 0; i < n; ++i)
            {
                if (tiles[i] >= g.count() || !TileGrid::whole(g.tile(tiles[i])) || slots[i] >= kSlots)
                {
                    return false;
                }

                p->emplace_back(tiles[i], slots[i]);
            }
        }

        return s.empty();
    }

    static bool inside(const TileGrid& g, std::uint32_t tile, const Moved& m)
    {
        if (tile >= g.count())
        {
            return false;
        }

        const Rect t = g.tile(tile);
        const int x = t.x + m.dx, y = t.y + m.dy;
        return x >= 0 && y >= 0 && x + t.width <= g.width && y + t.height <= g.height;
    }

private:
    static void put(std::string* s, std::size_t v)
    {
        *s += char(v & 0xFF);
        *s += char(v >> 8 & 0xFF);
    }

    // Reading past the end gives 0xFFFF, which nothing that is right begins with; what follows then fails.
    static std::uint16_t take(std::string_view* s)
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

    // As differences, which are alike and compress well.
    static void steps(std::string* s, const std::vector<std::uint16_t>& all)
    {
        std::uint16_t before = 0;
        for (const std::uint16_t v : all)
        {
            put(s, std::uint16_t(v - std::exchange(before, v)));
        }
    }

    static bool read(std::string_view* s, std::size_t n, std::vector<std::uint16_t>* out)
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
};

constexpr std::size_t kMaxPlan = 1024 * 1024;

void copyMoved(const Picture& from, const Rect& t, int dx, int dy, Picture* to)
{
    for (int y = 0; y < t.height; ++y)
    {
        std::memcpy(to->data() + std::ptrdiff_t(t.y + y) * to->stride() + t.x * 4,
                    from.pixels() + std::ptrdiff_t(t.y + dy + y) * from.stride() + (t.x + dx) * 4,
                    std::size_t(t.width) * 4);
    }
}

} // namespace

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
        std::erase_if(*tiles,
                      [&](std::uint32_t i)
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
                      });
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

            std::erase_if(*tiles,
                          [&](std::uint32_t i)
                          {
                              const Rect t = g.tile(i);
                              if (!Plan::inside(g, i, m) || !TileGrid::same(now, t, *last, t.x + dx, t.y + dy))
                              {
                                  return false;
                              }

                              m.tiles.push_back(std::uint16_t(i));
                              return true;
                          });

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

struct KeptTilesDecoder::State
{
    std::shared_ptr<Picture> picture;
    TilePack pack;
    Shelf shelf;

    static bool read(std::string_view* data, const TileGrid& g, Plan* plan)
    {
        if (data->size() < 4)
        {
            return false;
        }

        std::size_t size = 0;

        for (int i = 0; i < 4; ++i)
        {
            size |= std::size_t(static_cast<unsigned char>((*data)[std::size_t(i)])) << (8 * i);
        }

        data->remove_prefix(4);

        if (size == 0 || size > data->size())
        {
            return false;
        }

        const auto want = ZSTD_getFrameContentSize(data->data(), size);

        if (want == ZSTD_CONTENTSIZE_UNKNOWN || want == ZSTD_CONTENTSIZE_ERROR || want > kMaxPlan)
        {
            return false;
        }

        std::string text(std::size_t(want), '\0');

        if (ZSTD_decompress(text.data(), text.size(), data->data(), size) != want)
        {
            return false;
        }

        data->remove_prefix(size);
        return Plan::read(text, g, plan);
    }

    // On a picture of its own: the one before is where things are copied from, and may still be on screen.
    void apply(const Plan& plan, const TileGrid& g, Picture* to)
    {
        for (const auto& [tile, slot] : plan.kept)
        {
            shelf.take(slot, to, g.tile(tile));
        }

        for (const Plan::Moved& m : plan.moved)
        {
            for (const std::uint16_t t : m.tiles)
            {
                copyMoved(*picture, g.tile(t), m.dx, m.dy, to);
            }
        }

        for (const auto& [tile, slot] : plan.leaving)
        {
            shelf.put(slot, *picture, g.tile(tile));
        }
    }
};

KeptTilesDecoder::KeptTilesDecoder()
    : d(std::make_unique<State>())
{}

KeptTilesDecoder::~KeptTilesDecoder() = default;

ImagePtr KeptTilesDecoder::decode(const Packet& p, std::string* err)
{
    const auto refuse = [&](const char* why)
    {
        *err = why;
        return nullptr;
    };

    if (!Codecs::validSize(p.width, p.height))
    {
        return refuse("a picture of an impossible size");
    }

    const TileGrid g
    {
        p.width,
        p.height
    };

    const bool same = d->picture && d->picture->width() == p.width && d->picture->height() == p.height;
    if (!same && !p.key)
    {
        return refuse("a key picture is needed first");
    }

    if (p.data.empty())
    {
        return p.key ? refuse("an empty key picture") : ImagePtr(d->picture);
    }

    std::string_view data = p.data;
    Plan plan;

    if (!State::read(&data, g, &plan))
    {
        return refuse("a damaged picture");
    }

    if (p.key && !(plan.kept.empty() && plan.moved.empty() && plan.leaving.empty()))
    {
        return refuse("a damaged picture");
    }

    for (const auto& [tile, slot] : plan.kept)
    {
        if (!d->shelf.has(slot))
        {
            return refuse("a damaged picture");
        }
    }

    std::shared_ptr<Picture> next;
    const auto begin = [&]
    {
        next = p.key ? std::make_shared<Picture>(p.width, p.height) : std::make_shared<Picture>(*d->picture);

        if (p.key)
        {
            d->shelf.clear();
        }
        else
        {
            d->apply(plan, g, next.get());
        }

        return next.get();
    };

    if (data.empty() && !p.key)
    {
        begin();
    }
    else if (!d->pack.draw(data, g, p.key, begin))
    {
        return refuse("a damaged picture");
    }

    d->picture = std::move(next);
    return d->picture;
}

} // namespace updraft::desk
