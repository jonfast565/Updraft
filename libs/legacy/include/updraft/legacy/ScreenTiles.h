// +--------------------------------------------------------------------------------------------------+
// | File:        ScreenTiles.h                                                                       |
// | Description: Which parts of the screen changed since they were sent, packed for the viewer.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/RunTiles.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Screen.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace updraft::legacy
{

// Which parts of the screen changed since they were sent, packed for the viewer. It keeps a check sum of each tile
// instead of the whole picture, and reads the screen a row of tiles at a time, as long as there is time and room; the
// next packet goes on from there.
class UPDRAFT_LEGACY_EXPORT ScreenTiles
{
public:
    explicit ScreenTiles(Screen& screen)
        : m_screen(screen)
    {}

    // True when the screen has another size or other colours than what was sent: a key picture comes next.
    bool look();

    const Screen::Shape& shape() const { return m_shape; }

    // Every tile black, so the viewer has a picture at once; what is really there follows.
    std::string key();
    // What changed, `most` bytes and what the last tile has more, from as many rows as can be read in `milliseconds`.
    // Empty: nothing did there. False: the screen can't be read.
    bool changes(std::size_t most, int milliseconds, std::string* out);

private:
    static constexpr int kTile = desk::RunTiles::kTile;

    int across() const { return (m_shape.width + kTile - 1) / kTile; }

    int down() const { return (m_shape.height + kTile - 1) / kTile; }

    static int bitsOf(Screen::Layout l);
    static std::uint64_t sum(const std::uint8_t* rows, int stride, std::size_t bytes, int height);
    bool addRow(const std::uint8_t* rows, int stride, int height, std::size_t most,
                std::string* out); // from m_next on; false: there is no more room
    void pack(std::string* out, std::uint32_t tile, const std::uint8_t* rows, int stride, int width, int height);
    void numbers(const std::uint8_t* row, int width, std::uint8_t* out) const;
    void colours(const std::uint8_t* row, int width, std::uint32_t* out) const;

    Screen& m_screen;
    Screen::Shape m_shape;
    std::vector<std::uint64_t> m_sums; // 0 = has to be sent
    int m_next = 0;                    // the tile to go on with
    desk::RunTiles m_tiles;
    std::array<std::uint8_t, desk::RunTiles::kPixels> m_numbers{};
    std::vector<std::uint32_t> m_pixels;
};

} // namespace updraft::legacy
