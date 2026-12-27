// +--------------------------------------------------------------------------------------------------+
// | File:        TilePack.h                                                                          |
// | Description: Tiles with their pixels, compressed: tile count, tile numbers, piece count, each    |
// |              piece's compressed size, the pieces (all numbers 32-bit little-endian).             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TileGrid.h"
#include "updraft/desk/Image.h"
#include "updraft/desk/Picture.h"

#include <zstd.h>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::desk
{

// Tiles with their pixels, compressed: tile count, tile numbers, piece count, each piece's compressed size, the pieces
// (all numbers
// 32-bit little-endian). A piece is a zstd frame of three bytes a pixel, each colour as the difference from the pixel
// before.
class TilePack
{
public:
    static constexpr std::size_t kMaxPieces = 4; // compressed side by side, one thread each

    // Appends `tiles` of `now` to `out`, and copies them to `last`.
    bool pack(const Image& now, Picture* last, const std::vector<std::uint32_t>& tiles, std::string* out);

    // Draws only when every number holds. `all`: it has to have every tile. The picture is asked for once all is known
    // to be good.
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

    static std::size_t piecesFor(std::size_t tiles);
    static void take(const Image& now, const Rect& t, Picture* last, std::uint8_t* out);
    static void give(Picture* to, const Rect& t, const std::uint8_t* in);

    bool open(std::string_view data, const TileGrid& g, bool all);
    void put(const TileGrid& g, Picture* to);
    Ctx m_pieces[kMaxPieces];
    std::vector<std::uint32_t> m_tiles; // of the data opened last
    std::size_t m_count = 0;            // its pieces
};

} // namespace updraft::desk
