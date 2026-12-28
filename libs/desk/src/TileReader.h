// +--------------------------------------------------------------------------------------------------+
// | File:        TileReader.h                                                                        |
// | Description: Reads one tile after the other; the first thing that does not hold ends it.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Rect.h"
#include "updraft/desk/RunTiles.h"

#include <algorithm>
#include <string_view>

namespace updraft::desk
{

// Reads one tile after the other; the first thing that does not hold ends it.
class TileReader
{
    static constexpr int kTile = RunTiles::kTile;

public:
    TileReader(std::string_view data, int width, int height)
        : m_s(data),
          m_width(width),
          m_height(height)
    {}

    bool atEnd() const { return m_s.empty(); }

    std::uint32_t number() const { return m_tile; }

    std::uint32_t across() const { return std::uint32_t((m_width + kTile - 1) / kTile); }

    std::uint32_t count() const { return across() * std::uint32_t((m_height + kTile - 1) / kTile); }

    Rect place() const
    {
        const int x = int(m_tile % across()) * kTile;
        const int y = int(m_tile / across()) * kTile;

        return { x, y, std::min(kTile, m_width - x), std::min(kTile, m_height - y) };
    }

    const std::uint32_t* pixels() const { return m_pixels.data(); }

    bool next();

private:
    std::uint32_t byte()
    {
        const auto b = static_cast<unsigned char>(m_s[0]);

        m_s.remove_prefix(1);
        return b;
    }

    std::uint32_t number(int bytes);

    std::uint32_t colour()
    {
        const std::uint32_t currentByte = byte();
        const std::uint32_t otherByte = byte();

        return currentByte << 16 | otherByte << 8 | byte();
    }

    bool named(std::uint32_t n, std::uint32_t* out) const { return n < m_colours && (*out = m_list[n], true); }

    bool step();

    bool above(int n);

    bool repeat(int n);

    bool literal(int n);

    std::string_view m_s;
    int m_width;
    int m_height;
    int m_bits = 0;
    int m_row = 0;
    int m_total = 0;
    int m_at = 0;
    std::uint32_t m_tile = 0;
    std::uint32_t m_colours = 0;
    bool m_any = false;
    std::array<std::uint32_t, 256> m_list{};
    std::array<std::uint32_t, RunTiles::kPixels> m_pixels{};
};

} // namespace updraft::desk
