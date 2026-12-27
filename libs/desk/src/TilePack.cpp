#include "TilePack.h"

#include <algorithm>
#include <cstring>
#include <future>
#include <thread>

namespace updraft::desk
{

Rect TileGrid::tile(std::uint32_t i) const
{
    const int x = int(i % std::uint32_t(across())) * kTile, y = int(i / std::uint32_t(across())) * kTile;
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
        const Rect c = r.clipped(width, height);

        if (c.empty())
        {
            continue;
        }

        for (int y = c.y / kTile; y <= (c.y + c.height - 1) / kTile; ++y)
        {
            for (int x = c.x / kTile; x <= (c.x + c.width - 1) / kTile; ++x)
            {
                look[std::size_t(y) * std::size_t(across()) + std::size_t(x)] = 1;
            }
        }
    }

    std::vector<std::uint32_t> out;

    for (std::uint32_t i = 0; i < count(); ++i)
    {
        const Rect t = tile(i);
        if (look[i] && !same(*f.image, t, last, t.x, t.y))
        {
            out.push_back(i);
        }
    }

    return out;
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

namespace
{

constexpr std::size_t kTilesPerPiece = 32; // fewer are not worth another thread

struct Bytes
{
    static void put32(std::string* s, std::uint32_t v)
    {
        for (int i = 0; i < 4; ++i)
        {
            *s += char(v >> (8 * i));
        }
    }

    static bool take32(std::string_view* s, std::uint32_t* v)
    {
        if (s->size() < 4)
        {
            return false;
        }

        *v = 0;
        for (int i = 0; i < 4; ++i)
        {
            *v |= std::uint32_t(static_cast<unsigned char>((*s)[std::size_t(i)])) << (8 * i);
        }

        s->remove_prefix(4);
        return true;
    }
};

// Runs piece(i) for each piece, all but the first on their own threads.
template <class F>
void each(std::size_t pieces, F piece)
{
    std::vector<std::future<void>> others;

    for (std::size_t i = 1; i < pieces; ++i)
    {
        others.push_back(std::async(std::launch::async,
                                    [&piece, i]
                                    {
                                        piece(i);
                                    }));
    }

    piece(0);

    for (auto& f : others)
    {
        f.get();
    }
}

std::size_t piecesFor(std::size_t tiles)
{
    const std::size_t cores = std::max(1u, std::thread::hardware_concurrency());
    return std::clamp<std::size_t>(tiles / kTilesPerPiece, 1, std::min(TilePack::kMaxPieces, cores));
}

// Copies a tile into `last` and writes its three colours to `out`, each as the difference from the pixel before.
void take(const Image& now, const Rect& t, Picture* last, std::uint8_t* out)
{
    for (int y = t.y; y < t.y + t.height; ++y)
    {
        const std::uint8_t* from = now.pixels() + std::ptrdiff_t(y) * now.stride() + t.x * 4;
        std::memcpy(last->data() + std::ptrdiff_t(y) * last->stride() + t.x * 4, from, std::size_t(t.width) * 4);

        std::uint8_t b = 0, g = 0, r = 0;
        for (int x = 0; x < t.width; ++x, from += 4, out += 3)
        {
            out[0] = std::uint8_t(from[0] - b);
            out[1] = std::uint8_t(from[1] - g);
            out[2] = std::uint8_t(from[2] - r);
            b = from[0];
            g = from[1];
            r = from[2];
        }
    }
}

void give(Picture* to, const Rect& t, const std::uint8_t* in)
{
    for (int y = t.y; y < t.y + t.height; ++y)
    {
        std::uint8_t* out = to->data() + std::ptrdiff_t(y) * to->stride() + t.x * 4;
        std::uint8_t b = 0, g = 0, r = 0;
        for (int x = 0; x < t.width; ++x, out += 4, in += 3)
        {
            out[0] = b = std::uint8_t(b + in[0]);
            out[1] = g = std::uint8_t(g + in[1]);
            out[2] = r = std::uint8_t(r + in[2]);
            out[3] = 0xFF;
        }
    }
}

} // namespace

bool TilePack::pack(const Image& now, Picture* last, const std::vector<std::uint32_t>& tiles, std::string* data)
{
    const TileGrid g
    {
        now.width(),
        now.height()
    };

    const std::size_t n = piecesFor(tiles.size());
    std::string packed[kMaxPieces];
    each(n,
         [&](std::size_t i)
         {
             const std::size_t from = tiles.size() * i / n, to = tiles.size() * (i + 1) / n;
             Ctx& c = m_pieces[i];
             c.raw.resize(g.bytes(tiles, from, to));

             auto* out = reinterpret_cast<std::uint8_t*>(c.raw.data());
             for (std::size_t t = from; t < to; ++t)
             {
                 const Rect r = g.tile(tiles[t]);
                 take(now, r, last, out);
                 out += std::size_t(r.width) * std::size_t(r.height) * 3;
             }

             packed[i].resize(ZSTD_compressBound(c.raw.size()));
             const std::size_t size =
                 ZSTD_compressCCtx(c.c.get(), packed[i].data(), packed[i].size(), c.raw.data(), c.raw.size(), 1);
             packed[i].resize(ZSTD_isError(size) ? 0 : size);
         });
    Bytes::put32(data, std::uint32_t(tiles.size()));

    for (const std::uint32_t t : tiles)
    {
        Bytes::put32(data, t);
    }

    Bytes::put32(data, std::uint32_t(n));

    for (std::size_t i = 0; i < n; ++i)
    {
        if (packed[i].empty())
        {
            return false;
        }

        Bytes::put32(data, std::uint32_t(packed[i].size()));
    }

    for (std::size_t i = 0; i < n; ++i)
    {
        *data += packed[i];
    }

    return true;
}

bool TilePack::open(std::string_view s, const TileGrid& g, bool all)
{
    m_tiles.clear();
    std::uint32_t count = 0, pieces = 0;

    if (!Bytes::take32(&s, &count) || count == 0 || count > g.count() || s.size() / 4 < count ||
        (all && count != g.count()))
    {
        return false;
    }

    for (std::uint32_t i = 0, t = 0; i < count; ++i)
    {
        Bytes::take32(&s, &t);

        if (t >= g.count() || (i > 0 && t <= m_tiles.back()))
        {
            return false;
        }

        m_tiles.push_back(t);
    }

    if (!Bytes::take32(&s, &pieces) || pieces == 0 || pieces > kMaxPieces || pieces > count)
    {
        return false;
    }

    std::vector<std::uint32_t> sizes(pieces);

    for (std::uint32_t& size : sizes)
    {
        if (!Bytes::take32(&s, &size))
        {
            return false;
        }
    }

    std::vector<std::string_view> packed;

    for (const std::uint32_t size : sizes)
    {
        if (size == 0 || size > s.size())
        {
            return false;
        }

        packed.push_back(s.substr(0, size));
        s.remove_prefix(size);
    }

    if (!s.empty())
    {
        return false;
    }

    m_count = pieces;
    bool good[kMaxPieces] = {};
    each(m_count,
         [&](std::size_t i)
         {
             const std::size_t want =
                 g.bytes(m_tiles, m_tiles.size() * i / m_count, m_tiles.size() * (i + 1) / m_count);

             if (ZSTD_getFrameContentSize(packed[i].data(), packed[i].size()) != want)
             {
                 return;
             }

             m_pieces[i].raw.resize(want);
             good[i] = ZSTD_decompressDCtx(m_pieces[i].d.get(), m_pieces[i].raw.data(), want, packed[i].data(),
                                           packed[i].size()) == want;
         });
    return std::all_of(good, good + m_count,
                       [](bool ok)
                       {
                           return ok;
                       });
}

void TilePack::put(const TileGrid& g, Picture* to)
{
    each(m_count,
         [&](std::size_t i)
         {
             const auto* from = reinterpret_cast<const std::uint8_t*>(m_pieces[i].raw.data());
             for (std::size_t t = m_tiles.size() * i / m_count; t < m_tiles.size() * (i + 1) / m_count; ++t)
             {
                 const Rect r = g.tile(m_tiles[t]);
                 give(to, r, from);
                 from += std::size_t(r.width) * std::size_t(r.height) * 3;
             }
         });
}

} // namespace updraft::desk
