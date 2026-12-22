#include "updraft/desk/Tiles.h"

#include <zstd.h>

#include <algorithm>
#include <cstring>
#include <future>
#include <thread>

namespace updraft::desk {

namespace {

constexpr int kTile = TilesEncoder::kTile;
constexpr std::size_t kMaxPieces = 4;            // compressed side by side, one thread each
constexpr std::size_t kTilesPerPiece = 32;       // fewer are not worth another thread

struct Grid {
    int width, height;
    int across() const { return (width + kTile - 1) / kTile; }
    int down() const { return (height + kTile - 1) / kTile; }
    std::uint32_t count() const { return std::uint32_t(across()) * std::uint32_t(down()); }
    Rect tile(std::uint32_t i) const
    {
        const int x = int(i % std::uint32_t(across())) * kTile, y = int(i / std::uint32_t(across())) * kTile;
        return {x, y, std::min(kTile, width - x), std::min(kTile, height - y)};
    }
    std::size_t bytes(const std::vector<std::uint32_t> &tiles, std::size_t from, std::size_t to) const
    {
        std::size_t n = 0;
        for (std::size_t i = from; i < to; ++i) n += std::size_t(tile(tiles[i]).width) * std::size_t(tile(tiles[i]).height) * 3;
        return n;
    }
};

struct Bytes {
    static void put32(std::string *s, std::uint32_t v)
    {
        for (int i = 0; i < 4; ++i) *s += char(v >> (8 * i));
    }
    static std::uint32_t get32(std::string_view s, std::size_t at)
    {
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= std::uint32_t(static_cast<unsigned char>(s[at + std::size_t(i)])) << (8 * i);
        return v;
    }
};

// Runs piece(i) for each piece, all but the first on their own threads.
template <class F> void each(std::size_t pieces, F piece)
{
    std::vector<std::future<void>> others;
    for (std::size_t i = 1; i < pieces; ++i) others.push_back(std::async(std::launch::async, [&piece, i] { piece(i); }));
    piece(0);
    for (auto &f : others) f.get();
}

std::size_t piecesFor(std::size_t tiles)
{
    const std::size_t cores = std::max(1u, std::thread::hardware_concurrency());
    return std::clamp<std::size_t>(tiles / kTilesPerPiece, 1, std::min(kMaxPieces, cores));
}

struct Ctx {
    std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> c{ZSTD_createCCtx(), &ZSTD_freeCCtx};
    std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> d{ZSTD_createDCtx(), &ZSTD_freeDCtx};
    std::string raw;
};

} // namespace

struct TilesEncoder::State {
    std::shared_ptr<Picture> last;   // what the other side shows
    Ctx pieces[kMaxPieces];

    // The tiles that differ from `last`, looking only where the capture said something changed.
    std::vector<std::uint32_t> changed(const Grid &g, const Frame &f) const
    {
        std::vector<char> look(g.count(), f.dirty.empty() ? 1 : 0);
        for (const Rect &r : f.dirty) {
            const Rect c = r.clipped(g.width, g.height);
            if (c.empty()) continue;
            for (int y = c.y / kTile; y <= (c.y + c.height - 1) / kTile; ++y)
                for (int x = c.x / kTile; x <= (c.x + c.width - 1) / kTile; ++x) look[std::size_t(y) * std::size_t(g.across()) + std::size_t(x)] = 1;
        }
        std::vector<std::uint32_t> out;
        for (std::uint32_t i = 0; i < g.count(); ++i)
            if (look[i] && differs(*f.image, g.tile(i))) out.push_back(i);
        return out;
    }
    bool differs(const Image &now, const Rect &t) const
    {
        for (int y = t.y; y < t.y + t.height; ++y) {
            const std::uint8_t *a = now.pixels() + std::ptrdiff_t(y) * now.stride() + t.x * 4;
            const std::uint8_t *b = last->pixels() + std::ptrdiff_t(y) * last->stride() + t.x * 4;
            if (std::memcmp(a, b, std::size_t(t.width) * 4) != 0) return true;
        }
        return false;
    }
    // Copies a tile into `last` and writes its three colours to `out`, each as the difference from the pixel before.
    void take(const Image &now, const Rect &t, std::uint8_t *out) const
    {
        for (int y = t.y; y < t.y + t.height; ++y) {
            const std::uint8_t *from = now.pixels() + std::ptrdiff_t(y) * now.stride() + t.x * 4;
            std::memcpy(last->data() + std::ptrdiff_t(y) * last->stride() + t.x * 4, from, std::size_t(t.width) * 4);
            std::uint8_t b = 0, g = 0, r = 0;
            for (int x = 0; x < t.width; ++x, from += 4, out += 3) {
                out[0] = std::uint8_t(from[0] - b);
                out[1] = std::uint8_t(from[1] - g);
                out[2] = std::uint8_t(from[2] - r);
                b = from[0]; g = from[1]; r = from[2];
            }
        }
    }
};

TilesEncoder::TilesEncoder() : d(std::make_unique<State>()) {}
TilesEncoder::~TilesEncoder() = default;

// Data: tile count, tile numbers, piece count, each piece's compressed size, the pieces (all numbers 32-bit little-endian).
std::optional<Packet> TilesEncoder::encode(const Frame &f, bool key, std::string *err)
{
    const Image &now = *f.image;
    Packet p{Codec::Tiles, key, now.width(), now.height(), {}};
    if (!Codecs::validSize(p.width, p.height) || !now.pixels()) { *err = "the picture cannot be read"; return std::nullopt; }
    const Grid g{p.width, p.height};
    if (!d->last || d->last->width() != p.width || d->last->height() != p.height) {
        d->last = std::make_shared<Picture>(p.width, p.height);
        p.key = true;
    }
    std::vector<std::uint32_t> tiles;
    if (p.key) for (std::uint32_t i = 0; i < g.count(); ++i) tiles.push_back(i);
    else tiles = d->changed(g, f);
    if (tiles.empty()) return p;

    const std::size_t n = piecesFor(tiles.size());
    std::string packed[kMaxPieces];
    each(n, [&](std::size_t i) {
        const std::size_t from = tiles.size() * i / n, to = tiles.size() * (i + 1) / n;
        Ctx &c = d->pieces[i];
        c.raw.resize(g.bytes(tiles, from, to));
        auto *out = reinterpret_cast<std::uint8_t *>(c.raw.data());
        for (std::size_t t = from; t < to; ++t) {
            const Rect r = g.tile(tiles[t]);
            d->take(now, r, out);
            out += std::size_t(r.width) * std::size_t(r.height) * 3;
        }
        packed[i].resize(ZSTD_compressBound(c.raw.size()));
        const std::size_t size = ZSTD_compressCCtx(c.c.get(), packed[i].data(), packed[i].size(), c.raw.data(), c.raw.size(), 1);
        packed[i].resize(ZSTD_isError(size) ? 0 : size);
    });

    Bytes::put32(&p.data, std::uint32_t(tiles.size()));
    for (const std::uint32_t t : tiles) Bytes::put32(&p.data, t);
    Bytes::put32(&p.data, std::uint32_t(n));
    for (std::size_t i = 0; i < n; ++i) {
        if (packed[i].empty()) { *err = "cannot compress the picture"; d->last.reset(); return std::nullopt; }
        Bytes::put32(&p.data, std::uint32_t(packed[i].size()));
    }
    for (std::size_t i = 0; i < n; ++i) p.data += packed[i];
    return p;
}

struct TilesDecoder::State {
    std::shared_ptr<Picture> picture;
    Ctx pieces[kMaxPieces];

    static void put(Picture &to, const Rect &t, const std::uint8_t *in)
    {
        for (int y = t.y; y < t.y + t.height; ++y) {
            std::uint8_t *out = to.data() + std::ptrdiff_t(y) * to.stride() + t.x * 4;
            std::uint8_t b = 0, g = 0, r = 0;
            for (int x = 0; x < t.width; ++x, out += 4, in += 3) {
                out[0] = b = std::uint8_t(b + in[0]);
                out[1] = g = std::uint8_t(g + in[1]);
                out[2] = r = std::uint8_t(r + in[2]);
                out[3] = 0xFF;
            }
        }
    }
};

TilesDecoder::TilesDecoder() : d(std::make_unique<State>()) {}
TilesDecoder::~TilesDecoder() = default;

namespace {
// A packet taken apart; nothing is drawn unless every number in it holds.
struct Parsed {
    std::vector<std::uint32_t> tiles;
    std::vector<std::string_view> pieces;

    static bool read(const Packet &p, const Grid &g, Parsed *out)
    {
        std::string_view s = p.data;
        const auto take = [&s](std::uint32_t *v) {
            if (s.size() < 4) return false;
            *v = Bytes::get32(s, 0);
            s.remove_prefix(4);
            return true;
        };
        std::uint32_t count = 0, pieces = 0;
        if (!take(&count) || count == 0 || count > g.count() || s.size() / 4 < count || (p.key && count != g.count())) return false;
        for (std::uint32_t i = 0, t = 0; i < count; ++i) {
            take(&t);
            if (t >= g.count() || (i > 0 && t <= out->tiles.back())) return false;
            out->tiles.push_back(t);
        }
        if (!take(&pieces) || pieces == 0 || pieces > kMaxPieces || pieces > count) return false;
        std::vector<std::uint32_t> sizes(pieces);
        for (std::uint32_t &size : sizes) if (!take(&size)) return false;
        for (const std::uint32_t size : sizes) {
            if (size == 0 || size > s.size()) return false;
            out->pieces.push_back(s.substr(0, size));
            s.remove_prefix(size);
        }
        return s.empty();
    }
};
} // namespace

ImagePtr TilesDecoder::decode(const Packet &p, std::string *err)
{
    const auto refuse = [&](const char *why) { *err = why; return nullptr; };
    if (!Codecs::validSize(p.width, p.height)) return refuse("a picture of an impossible size");
    const bool same = d->picture && d->picture->width() == p.width && d->picture->height() == p.height;
    if (!same && !p.key) return refuse("a key picture is needed first");
    if (p.data.empty()) return p.key ? refuse("an empty key picture") : ImagePtr(d->picture);
    const Grid g{p.width, p.height};
    Parsed in;
    if (!Parsed::read(p, g, &in)) return refuse("a damaged picture");

    const std::size_t n = in.pieces.size();
    bool good[kMaxPieces] = {};
    each(n, [&](std::size_t i) {
        const std::size_t want = g.bytes(in.tiles, in.tiles.size() * i / n, in.tiles.size() * (i + 1) / n);
        if (ZSTD_getFrameContentSize(in.pieces[i].data(), in.pieces[i].size()) != want) return;
        d->pieces[i].raw.resize(want);
        good[i] = ZSTD_decompressDCtx(d->pieces[i].d.get(), d->pieces[i].raw.data(), want, in.pieces[i].data(), in.pieces[i].size()) == want;
    });
    for (std::size_t i = 0; i < n; ++i) if (!good[i]) return refuse("a damaged picture");

    // the last picture may still be on screen: draw on a copy unless nobody else has it
    if (!same) d->picture = std::make_shared<Picture>(p.width, p.height);
    else if (d->picture.use_count() > 1) d->picture = std::make_shared<Picture>(*d->picture);
    each(n, [&](std::size_t i) {
        const auto *from = reinterpret_cast<const std::uint8_t *>(d->pieces[i].raw.data());
        for (std::size_t t = in.tiles.size() * i / n; t < in.tiles.size() * (i + 1) / n; ++t) {
            const Rect r = g.tile(in.tiles[t]);
            State::put(*d->picture, r, from);
            from += std::size_t(r.width) * std::size_t(r.height) * 3;
        }
    });
    return d->picture;
}

} // namespace updraft::desk
