#include "updraft/desk/RunTiles.h"

#include <algorithm>

namespace updraft::desk
{

namespace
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
        const Pixel *p = m_p + std::ptrdiff_t(y) * m_width, *above = y > 0 ? p - m_width : nullptr;
        int from = 0, x = 0;

        while (x < m_width)
        {
            int same = 0, run = 1;

            while (above && x + same < m_width && p[x + same] == above[x + same])
            {
                ++same;
            }

            while (x + run < m_width && p[x + run] == p[x])
            {
                ++run;
            }

            const bool takesAbove = same >= leastAbove() && (same >= run || run < leastRun());

            if (!takesAbove && run < leastRun())
            {
                ++x;
                continue;
            }

            literal(p + from, x - from);

            if (takesAbove)
            {
                *m_out += char(0x80 | (same - 1));
            }
            else
            {
                repeat(p[x], run);
            }

            x += takesAbove ? same : run;
            from = x;
        }

        literal(p + from, m_width - from);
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
    int m_width, m_height, m_bits;
};

} // namespace

void RunTiles::head(std::string* data, std::uint32_t tile, const std::uint32_t* colours, std::size_t count)
{
    for (int i = 0; i < 4; ++i)
    {
        *data += char(tile >> (8 * i));
    }

    *data += char(count);
    *data += char(count >> 8);

    for (std::size_t i = 0; i < count; ++i)
    {
        *data += char(colours[i] >> 16), *data += char(colours[i] >> 8), *data += char(colours[i]);
    }
}

void RunTiles::addPlain(std::string* data, std::uint32_t tile, std::uint32_t colour)
{
    head(data, tile, &colour, 1);
}

bool RunTiles::list(const std::uint32_t* pixels, std::size_t count)
{
    m_find.fill(-1);
    m_count = 0;

    std::uint32_t last = ~0u;
    std::uint8_t number = 0;
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::uint32_t c = pixels[i];
        if (c != last)
        {
            std::size_t at = (c ^ c >> 7 ^ c >> 15) % m_find.size();

            while (m_find[at] >= 0 && m_colours[std::size_t(m_find[at])] != c)
            {
                at = (at + 1) % m_find.size();
            }

            if (m_find[at] < 0)
            {
                if (m_count == m_colours.size())
                {
                    return false;
                }

                m_colours[m_count] = c;
                m_find[at] = std::int16_t(m_count++);
            }

            number = std::uint8_t(m_find[at]);
            last = c;
        }

        m_numbers[i] = number;
    }

    return true;
}

void RunTiles::add(std::string* data, std::uint32_t tile, const std::uint32_t* pixels, int width, int height)
{
    if (!list(pixels, std::size_t(width) * std::size_t(height)))
    {
        head(data, tile, nullptr, 0);
        return Steps<std::uint32_t>(data, pixels, width, height, 24).write();
    }

    head(data, tile, m_colours.data(), m_count);

    if (m_count > 1)
    {
        Steps<std::uint8_t>(data, m_numbers.data(), width, height, bitsFor(m_count)).write();
    }
}

void RunTiles::add(std::string* data, std::uint32_t tile, const std::uint8_t* pixels, const std::uint32_t* palette,
                   int width, int height)
{
    const std::size_t count = std::size_t(width) * std::size_t(height);
    std::array<std::int16_t, 256> number;
    number.fill(-1);
    m_count = 0;

    for (std::size_t i = 0; i < count; ++i)
    {
        std::int16_t& n = number[pixels[i]];

        if (n < 0)
        {
            n = std::int16_t(m_count);
            m_colours[m_count++] = palette[pixels[i]] & 0xFFFFFF;
        }

        m_numbers[i] = std::uint8_t(n);
    }

    head(data, tile, m_colours.data(), m_count);

    if (m_count > 1)
    {
        Steps<std::uint8_t>(data, m_numbers.data(), width, height, bitsFor(m_count)).write();
    }
}

} // namespace updraft::desk
