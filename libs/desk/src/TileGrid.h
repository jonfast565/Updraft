// +--------------------------------------------------------------------------------------------------+
// | File:        TileGrid.h                                                                          |
// | Description: A picture cut into tiles, numbered row by row; those at the right and the bottom    |
// |              may be smaller.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Frame.h"
#include "updraft/desk/Image.h"
#include "updraft/desk/Picture.h"
#include "updraft/desk/Rect.h"

#include <zstd.h>
#include <cstdint>
#include <vector>

namespace updraft::desk
{

// A picture cut into tiles, numbered row by row; those at the right and the bottom may be smaller.
struct TileGrid
{
    static constexpr int kTile = 64;
    int width;
    int height;

    int across() const { return (width + kTile - 1) / kTile; }

    int down() const { return (height + kTile - 1) / kTile; }

    std::uint32_t count() const { return std::uint32_t(across()) * std::uint32_t(down()); }

    Rect tile(std::uint32_t i) const;

    static bool whole(const Rect& r) { return r.width == kTile && r.height == kTile; }

    std::size_t bytes(const std::vector<std::uint32_t>& tiles, std::size_t from, std::size_t to) const;
    // The tiles that differ from `last`, looking only where the capture said something changed.
    std::vector<std::uint32_t> changed(const Frame& f, const Picture& last) const;
    static bool same(const Image& a, const Rect& at, const Image& b, int bx, int by);

private:
    void mark(const Rect& rect, std::vector<char>* tiles) const; // those it touches
};

} // namespace updraft::desk
