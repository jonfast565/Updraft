#pragma once
#include "updraft/desk/Types.h"

#include <zstd.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::desk
{

// A picture cut into tiles, numbered row by row; those at the right and the bottom may be smaller.
struct TileGrid
{
    static constexpr int kTile = 64;
    int width, height;

    int across() const { return (width + kTile - 1) / kTile; }

    int down() const { return (height + kTile - 1) / kTile; }

    std::uint32_t count() const { return std::uint32_t(across()) * std::uint32_t(down()); }

    Rect tile(std::uint32_t i) const;

    static bool whole(const Rect& r) { return r.width == kTile && r.height == kTile; }

    std::size_t bytes(const std::vector<std::uint32_t>& tiles, std::size_t from, std::size_t to) const;
    // The tiles that differ from `last`, looking only where the capture said something changed.
    std::vector<std::uint32_t> changed(const Frame& f, const Picture& last) const;
    static bool same(const Image& a, const Rect& at, const Image& b, int bx, int by);
};

// Tiles with their pixels, compressed: tile count, tile numbers, piece count, each piece's compressed size, the pieces (all numbers
// 32-bit little-endian). A piece is a zstd frame of three bytes a pixel, each colour as the difference from the pixel before.
class TilePack
{
public:
    static constexpr std::size_t kMaxPieces = 4; // compressed side by side, one thread each

    // Appends `tiles` of `now` to `out`, and copies them to `last`.
    bool pack(const Image& now, Picture* last, const std::vector<std::uint32_t>& tiles, std::string* out);

    // Draws only when every number holds. `all`: it has to have every tile. The picture is asked for once all is known to be good.
    template <class PictureFn>
    bool draw(std::string_view data, const TileGrid& g, bool all, PictureFn picture)
    {
        if (!open(data, g, all))
        {
            return false;
        }

        put(g, picture());
        return true;
    }

private:
    struct Ctx
    {
        std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> c{ ZSTD_createCCtx(), &ZSTD_freeCCtx };
        std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> d{ ZSTD_createDCtx(), &ZSTD_freeDCtx };
        std::string raw;
    };

    bool open(std::string_view data, const TileGrid& g, bool all);
    void put(const TileGrid& g, Picture* to);
    Ctx m_pieces[kMaxPieces];
    std::vector<std::uint32_t> m_tiles; // of the data opened last
    std::size_t m_count = 0;            // its pieces
};

} // namespace updraft::desk
