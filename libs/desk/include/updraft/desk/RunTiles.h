// +--------------------------------------------------------------------------------------------------+
// | File:        RunTiles.h                                                                          |
// | Description: Lossless pictures that a computer of 1990 can make with a few kilobytes of memory:  |
// |              64x64 tiles, each on its own, without a compression library.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace updraft::desk
{

// Lossless pictures that a computer of 1990 can make with a few kilobytes of memory: 64x64 tiles, each on its own,
// without a compression library. Data is one tile after the other, numbers in little-endian, tile numbers rising:
//
//   u32 tile   u16 colours   colours x (red, green, blue)   steps
//
// `colours` is 1 to 256, and pixels are numbers of the list in 0, 1, 2, 4 or 8 bits, whatever the list needs; or 0, and
// pixels are red, green, blue. A tile of one colour has no steps. Else they give its pixels in reading order, exactly
// as many as it has:
//
//   00nnnnnn   n+1 pixels follow, packed from the highest bit, the last byte filled with zeros
//   01nnnnnn   one pixel follows (a whole byte, or three), n+2 times
//   10nnnnnn   n+1 pixels as in the row above
//   11nnnnnn   n+1 whole rows as the one above them, at the start of a row
class UPDRAFT_DESK_EXPORT RunTiles
{
public:
    static constexpr int kTile = 64;
    static constexpr std::size_t kPixels = kTile * kTile;
    static constexpr std::size_t kMaxTile = 6 + 256 * 3 + kPixels * 3 + kPixels; // more than one ever takes

    // Pixels 0x00RRGGBB, `width` to a row.
    void add(std::string* data, std::uint32_t tile, const std::uint32_t* pixels, int width, int height);
    // Pixels are numbers of `palette`, which has 256 colours.
    void add(std::string* data, std::uint32_t tile, const std::uint8_t* pixels, const std::uint32_t* palette, int width,
             int height);
    static void addPlain(std::string* data, std::uint32_t tile, std::uint32_t colour); // all of it

    static int bitsFor(std::size_t colours)
    {
        return colours == 0 ? 24 : colours == 1 ? 0 : colours <= 2 ? 1 : colours <= 4 ? 2 : colours <= 16 ? 4 : 8;
    }

private:
    bool list(const std::uint32_t* pixels,
              std::size_t count);       // fills m_colours and m_numbers; false: more than 256 colours
    int numberOf(std::uint32_t colour); // in m_colours, where a new one goes; -1: that is full
    static void head(std::string* data, std::uint32_t tile, const std::uint32_t* colours, std::size_t count);

    std::array<std::uint32_t, 256> m_colours{};
    std::array<std::uint8_t, kPixels> m_numbers{};
    std::array<std::int16_t, 1024> m_find{};
    std::size_t m_count = 0;
};

} // namespace updraft::desk
