// +--------------------------------------------------------------------------------------------------+
// | File:        Plan.h                                                                              |
// | Description: What a packet says besides new pixels.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TileGrid.h"

#include <cstring>
#include <string>
#include <string_view>
#include <utility>

namespace updraft::desk
{

// What a packet says besides new pixels. In this order: `kept` from the shelf, `moved` from the picture before, and
// `leaving` onto the shelf, from the picture before too. 16-bit numbers, little-endian.
struct Plan
{
    using Pairs = std::vector<std::pair<std::uint16_t, std::uint16_t>>; // tile, slot

    struct Moved
    {
        std::int16_t dx;
        std::int16_t dy;
        std::vector<std::uint16_t> tiles;
    };

    Pairs kept;
    Pairs leaving;
    std::vector<Moved> moved;

    std::string text() const;

    static bool read(std::string_view s, const TileGrid& g, Plan* out);

    static bool inside(const TileGrid& g, std::uint32_t tile, const Moved& m);

private:
    static void put(std::string* s, std::size_t v)
    {
        *s += char(v & 0xFF);
        *s += char(v >> 8 & 0xFF);
    }

    // Reading past the end gives 0xFFFF, which nothing that is right begins with; what follows then fails.
    static std::uint16_t take(std::string_view* s);

    // As differences, which are alike and compress well.
    static void steps(std::string* s, const std::vector<std::uint16_t>& all)
    {
        std::uint16_t before = 0;
        for (const std::uint16_t v : all)
        {
            put(s, std::uint16_t(v - std::exchange(before, v)));
        }
    }

    static bool read(std::string_view* s, std::size_t n, std::vector<std::uint16_t>* out);
    static bool readMoved(std::string_view* s, const TileGrid& g, Moved* out);
    static bool readPairs(std::string_view* s, const TileGrid& g, Pairs* out);
};

} // namespace updraft::desk
