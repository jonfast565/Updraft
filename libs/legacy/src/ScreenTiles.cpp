#include "updraft/legacy/ScreenTiles.h"

#include <algorithm>
#include <cstring>

namespace updraft::legacy
{

using Layout = Screen::Layout;

int ScreenTiles::bitsOf(Layout l)
{
    switch (l)
    {
    case Layout::Bits1:
        return 1;
    case Layout::Bits2:
        return 2;
    case Layout::Bits4:
        return 4;
    case Layout::Bits8:
        return 8;
    case Layout::Rgb555Big:
        return 16;
    case Layout::Bgr24:
        return 24;
    case Layout::Xrgb32:
        return 32;
    }

    return 32;
}

bool ScreenTiles::look()
{
    Screen::Shape now = m_screen.shape();

    now.palette.resize(256);

    if (now == m_shape && !m_sums.empty())
    {
        return false;
    }

    m_shape = std::move(now);
    return true;
}

std::string ScreenTiles::key()
{
    m_sums.assign(std::size_t(across()) * std::size_t(down()), 0);
    m_next = 0;

    std::string out;

    out.reserve(m_sums.size() * 9);

    for (std::size_t i = 0; i < m_sums.size(); ++i)
    {
        desk::RunTiles::addPlain(&out, std::uint32_t(i), 0);
    }

    return out;
}

// Two sums of 32 bits, for processors that have no more: two different tiles with the same are not to be expected.
std::uint64_t ScreenTiles::sum(const std::uint8_t* rows, int stride, std::size_t bytes, int height)
{
    std::uint32_t a = 0x811C9DC5u;
    std::uint32_t b = 0x9E3779B9u;

    const auto take = [&a, &b](std::uint32_t word)
    {
        a = (a ^ word) * 0x01000193u;
        a ^= a >> 15;
        b = (b << 5 | b >> 27) + word * 0x85EBCA6Bu;
    };

    for (int y = 0; y < height; ++y, rows += stride)
    {
        std::size_t i = 0;

        for (std::uint32_t word = 0; i + 4 <= bytes; i += 4)
        {
            std::memcpy(&word, rows + i, 4);
            take(word);
        }

        for (; i < bytes; ++i)
        {
            take(rows[i]);
        }
    }

    const std::uint64_t both = std::uint64_t(a) << 32 | b;

    return both ? both : 1;
}

void ScreenTiles::numbers(const std::uint8_t* row, int width, std::uint8_t* out) const
{
    const int bits = bitsOf(m_shape.layout);

    if (bits == 8)
    {
        std::copy_n(row, width, out);
        return;
    }

    const int each = 8 / bits;
    const int mask = (1 << bits) - 1;
    for (int x = 0; x < width; ++x)
    {
        out[x] = std::uint8_t(row[x / each] >> (8 - bits - x % each * bits) & mask);
    }
}

void ScreenTiles::colours(const std::uint8_t* row, int width, std::uint32_t* out) const
{
    const auto wide = [](std::uint32_t five)
    {
        return five << 3 | five >> 2;
    };

    for (int x = 0; x < width; ++x)
    {
        if (m_shape.layout == Layout::Rgb555Big)
        {
            const std::uint32_t v = std::uint32_t(row[2 * x]) << 8 | row[2 * x + 1];

            out[x] = wide(v >> 10 & 31) << 16 | wide(v >> 5 & 31) << 8 | wide(v & 31);
        }
        else if (m_shape.layout == Layout::Bgr24)
        {
            out[x] = std::uint32_t(row[3 * x + 2]) << 16 | std::uint32_t(row[3 * x + 1]) << 8 | row[3 * x];
        }
        else
        {
            out[x] = std::uint32_t(row[4 * x + 1]) << 16 | std::uint32_t(row[4 * x + 2]) << 8 | row[4 * x + 3];
        }
    }
}

void ScreenTiles::pack(std::string* out, std::uint32_t tile, const std::uint8_t* rows, int stride, int width,
                       int height)
{
    if (bitsOf(m_shape.layout) <= 8)
    {
        for (int y = 0; y < height; ++y)
        {
            numbers(rows + std::ptrdiff_t(y) * stride, width, m_numbers.data() + std::ptrdiff_t(y) * width);
        }

        return m_tiles.add(out, tile, m_numbers.data(), m_shape.palette.data(), width, height);
    }

    m_pixels.resize(desk::RunTiles::kPixels);

    for (int y = 0; y < height; ++y)
    {
        colours(rows + std::ptrdiff_t(y) * stride, width, m_pixels.data() + std::ptrdiff_t(y) * width);
    }

    m_tiles.add(out, tile, m_pixels.data(), width, height);
}

// A packet's tiles have rising numbers, so it ends at the bottom of the screen at the latest.
bool ScreenTiles::changes(std::size_t most, int milliseconds, std::string* out)
{
    const std::uint64_t began = m_screen.milliseconds();
    do
    {
        const int row = m_next / across();
        const int y = row * kTile;
        const int height = std::min(kTile, m_shape.height - y);
        int stride = 0;
        const std::uint8_t* rows = m_screen.rows(y, height, &stride);

        if (!rows)
        {
            return false;
        }

        if (!addRow(rows, stride, height, most, out))
        {
            return true;
        }

        if (m_next == across() * down())
        {
            m_next = 0;
            return true;
        }
    } while (m_screen.milliseconds() - began < std::uint64_t(milliseconds));

    return true;
}

bool ScreenTiles::addRow(const std::uint8_t* rows, int stride, int height, std::size_t most, std::string* out)
{
    const std::size_t tileBytes = std::size_t(kTile * bitsOf(m_shape.layout) / 8);
    for (int x = m_next % across(); x < across(); ++x, ++m_next)
    {
        if (out->size() >= most)
        {
            return false;
        }

        const int width = std::min(kTile, m_shape.width - x * kTile);
        const std::uint8_t* at = rows + std::size_t(x) * tileBytes;
        const std::uint64_t now = sum(at, stride, std::size_t(width * bitsOf(m_shape.layout) + 7) / 8, height);

        if (now == m_sums[std::size_t(m_next)])
        {
            continue;
        }

        m_sums[std::size_t(m_next)] = now;
        pack(out, std::uint32_t(m_next), at, stride, width, height);
    }

    return true;
}

} // namespace updraft::legacy
