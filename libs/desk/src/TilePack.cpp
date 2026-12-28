#include "TilePack.h"

#include "Bytes.h"
#include "TileGrid.h"

#include <algorithm>
#include <cstring>
#include <future>
#include <thread>

namespace updraft::desk
{

namespace
{

constexpr std::size_t kTilesPerPiece = 32; // fewer are not worth another thread

// Runs piece(i) for each piece, all but the first on their own threads.
template <class F>
void each(std::size_t pieces, F piece)
{
    std::vector<std::future<void>> others;

    for (std::size_t i = 1; i < pieces; ++i)
    {
        auto work = [&piece, i]
        {
            piece(i);
        };

        others.push_back(std::async(std::launch::async, std::move(work)));
    }

    piece(0);

    for (auto& f : others)
    {
        f.get();
    }
}

}

std::size_t TilePack::piecesFor(std::size_t tiles)
{
    const std::size_t cores = std::max(1u, std::thread::hardware_concurrency());

    return std::clamp<std::size_t>(tiles / kTilesPerPiece, 1, std::min(TilePack::kMaxPieces, cores));
}

// Copies a tile into `last` and writes its three colours to `out`, each as the difference from the pixel before.
void TilePack::take(const Image& now, const Rect& t, Picture* last, std::uint8_t* out)
{
    for (int y = t.y; y < t.y + t.height; ++y)
    {
        const std::uint8_t* from = now.pixels() + std::ptrdiff_t(y) * now.stride() + t.x * 4;

        std::memcpy(last->data() + std::ptrdiff_t(y) * last->stride() + t.x * 4, from, std::size_t(t.width) * 4);

        std::uint8_t b = 0;
        std::uint8_t g = 0;
        std::uint8_t r = 0;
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

void TilePack::give(Picture* to, const Rect& t, const std::uint8_t* in)
{
    for (int y = t.y; y < t.y + t.height; ++y)
    {
        std::uint8_t* out = to->data() + std::ptrdiff_t(y) * to->stride() + t.x * 4;
        std::uint8_t b = 0;
        std::uint8_t g = 0;
        std::uint8_t r = 0;
        for (int x = 0; x < t.width; ++x, out += 4, in += 3)
        {
            out[0] = b = std::uint8_t(b + in[0]);
            out[1] = g = std::uint8_t(g + in[1]);
            out[2] = r = std::uint8_t(r + in[2]);
            out[3] = 0xFF;
        }
    }
}

bool TilePack::pack(const Image& now, Picture* last, const std::vector<std::uint32_t>& tiles, std::string* data)
{
    const TileGrid grid
    {
        now.width(),
        now.height()
    };

    const std::size_t n = piecesFor(tiles.size());
    std::string packed[kMaxPieces];

    const auto packPiece = [&](std::size_t i)
    {
        const std::size_t from = tiles.size() * i / n;
        const std::size_t to = tiles.size() * (i + 1) / n;
        Ctx& context = m_pieces[i];

        context.raw.resize(grid.bytes(tiles, from, to));

        auto* out = reinterpret_cast<std::uint8_t*>(context.raw.data());
        for (std::size_t t = from; t < to; ++t)
        {
            const Rect rect = grid.tile(tiles[t]);

            take(now, rect, last, out);
            out += std::size_t(rect.width) * std::size_t(rect.height) * 3;
        }

        packed[i].resize(ZSTD_compressBound(context.raw.size()));

        const std::size_t size = ZSTD_compressCCtx(context.c.get(), packed[i].data(), packed[i].size(),
                                                   context.raw.data(), context.raw.size(), 1);

        packed[i].resize(ZSTD_isError(size) ? 0 : size);
    };

    each(n, packPiece);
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

    std::uint32_t count = 0;
    std::uint32_t pieces = 0;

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

    const auto from = [&](std::size_t i)
    {
        const std::size_t want = g.bytes(m_tiles, m_tiles.size() * i / m_count, m_tiles.size() * (i + 1) / m_count);

        if (ZSTD_getFrameContentSize(packed[i].data(), packed[i].size()) != want)
        {
            return;
        }

        m_pieces[i].raw.resize(want);
        good[i] = ZSTD_decompressDCtx(m_pieces[i].d.get(), m_pieces[i].raw.data(), want, packed[i].data(),
                                      packed[i].size()) == want;
    };

    each(m_count, from);

    const auto matches = [](bool ok)
    {
        return ok;
    };

    return std::all_of(good, good + m_count, matches);
}

void TilePack::put(const TileGrid& g, Picture* to)
{
    const auto unpackPiece = [&](std::size_t i)
    {
        const auto* from = reinterpret_cast<const std::uint8_t*>(m_pieces[i].raw.data());
        for (std::size_t t = m_tiles.size() * i / m_count; t < m_tiles.size() * (i + 1) / m_count; ++t)
        {
            const Rect rect = g.tile(m_tiles[t]);

            give(to, rect, from);
            from += std::size_t(rect.width) * std::size_t(rect.height) * 3;
        }
    };

    each(m_count, unpackPiece);
}

} // namespace updraft::desk
