// +--------------------------------------------------------------------------------------------------+
// | File:        Steps.h                                                                             |
// | Description: Writes the steps of one tile.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <cstddef>
#include <string>

namespace updraft::desk
{

// Writes the steps of one tile. Pixel is a number of the tile's list, or a colour.
template <class Pixel>
class Steps
{
public:
    Steps(std::string* out, const Pixel* pixels, int width, int height, int bits)
        : m_out(out),
          m_p(pixels),
          m_width(width),
          m_height(height),
          m_bits(bits)
    {}

    void write()
    {
        for (int y = 0; y < m_height;)
        {
            if (const int rows = sameRows(y); rows > 0)
            {
                *m_out += char(0xC0 | (rows - 1));
                y += rows;
            }
            else
            {
                row(y++);
            }
        }
    }

private:
    // What a run has to have to be shorter than its pixels.
    int leastRun() const { return m_bits == 1 ? 24 : m_bits == 2 ? 12 : m_bits == 4 ? 7 : m_bits == 8 ? 4 : 2; }

    int leastAbove() const { return m_bits == 1 ? 17 : m_bits == 2 ? 9 : m_bits == 4 ? 5 : m_bits == 8 ? 3 : 1; }

    int sameRows(int y) const
    {
        const Pixel* above = m_p + std::ptrdiff_t(y - 1) * m_width;
        int n = 0;

        while (y > 0 && y + n < m_height && n < 64 &&
               std::equal(above, above + m_width, above + std::ptrdiff_t(n + 1) * m_width))
        {
            ++n;
        }

        return n;
    }

    void row(int y)
    {
        const Pixel* pixel = m_p + std::ptrdiff_t(y) * m_width;
        const Pixel* above = y > 0 ? pixel - m_width : nullptr;
        int from = 0;

        int x = 0;
        while (x < m_width)
        {
            int same = 0;
            int run = 1;

            while (above && x + same < m_width && pixel[x + same] == above[x + same])
            {
                ++same;
            }

            while (x + run < m_width && pixel[x + run] == pixel[x])
            {
                ++run;
            }

            const bool takesAbove = same >= leastAbove() && (same >= run || run < leastRun());

            if (!takesAbove && run < leastRun())
            {
                ++x;
                continue;
            }

            literal(pixel + from, x - from);

            if (takesAbove)
            {
                *m_out += char(0x80 | (same - 1));
            }
            else
            {
                repeat(pixel[x], run);
            }

            x += takesAbove ? same : run;
            from = x;
        }

        literal(pixel + from, m_width - from);
    }

    void repeat(Pixel v, int count)
    {
        *m_out += char(0x40 | (count - 2));
        whole(v);
    }

    void whole(Pixel v)
    {
        if (m_bits == 24)
        {
            *m_out += char(v >> 16), *m_out += char(v >> 8);
        }

        *m_out += char(v);
    }

    void literal(const Pixel* p, int count)
    {
        if (count == 0)
        {
            return;
        }

        *m_out += char(count - 1);

        if (m_bits >= 8)
        {
            for (int i = 0; i < count; ++i)
            {
                whole(p[i]);
            }

            return;
        }

        unsigned byte = 0;
        int have = 0;

        for (int i = 0; i < count; ++i)
        {
            byte = byte << m_bits | unsigned(p[i]);

            if ((have += m_bits) == 8)
            {
                *m_out += char(byte);
                byte = 0;
                have = 0;
            }
        }

        if (have)
        {
            *m_out += char(byte << (8 - have));
        }
    }

    std::string* m_out;
    const Pixel* m_p;
    int m_width;
    int m_height;
    int m_bits;
};

} // namespace updraft::desk
