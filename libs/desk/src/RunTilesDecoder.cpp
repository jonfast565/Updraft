#include "updraft/desk/RunTiles.h"

#include <algorithm>
#include <string_view>

namespace updraft::desk
{

namespace
{

constexpr int kTile = RunTiles::kTile;

// Reads one tile after the other; the first thing that does not hold ends it.
class TileReader
{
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
        const int x = int(m_tile % across()) * kTile, y = int(m_tile / across()) * kTile;
        return { x, y, std::min(kTile, m_width - x), std::min(kTile, m_height - y) };
    }

    const std::uint32_t* pixels() const { return m_pixels.data(); }

    bool next()
    {
        if (m_s.size() < 6)
        {
            return false;
        }

        const std::uint32_t tile = number(4), colours = number(2);

        if (tile >= count() || (m_any && tile <= m_tile) || colours > 256 || m_s.size() < colours * 3)
        {
            return false;
        }

        m_tile = tile;
        m_any = true;
        m_colours = colours;

        for (std::uint32_t i = 0; i < colours; ++i)
        {
            m_list[i] = colour();
        }

        m_bits = RunTiles::bitsFor(colours);
        const Rect r = place();
        m_row = r.width;
        m_total = r.width * r.height;

        if (colours == 1)
        {
            return std::fill_n(m_pixels.begin(), m_total, m_list[0]), true;
        }

        m_at = 0;

        while (m_at < m_total)
        {
            if (!step())
            {
                return false;
            }
        }

        return true;
    }

private:
    std::uint32_t byte()
    {
        const auto b = static_cast<unsigned char>(m_s[0]);
        m_s.remove_prefix(1);
        return b;
    }

    std::uint32_t number(int bytes)
    {
        std::uint32_t v = 0;

        for (int i = 0; i < bytes; ++i)
        {
            v |= byte() << (8 * i);
        }

        return v;
    }

    std::uint32_t colour()
    {
        const std::uint32_t r = byte(), g = byte();
        return r << 16 | g << 8 | byte();
    }

    bool named(std::uint32_t n, std::uint32_t* out) const { return n < m_colours && (*out = m_list[n], true); }

    bool step()
    {
        if (m_s.empty())
        {
            return false;
        }

        const std::uint32_t b = byte();
        const int n = int(b & 63) + 1;
        switch (b >> 6)
        {
        case 0:
            return m_at + n <= m_total && literal(n);
        case 1:
            return m_at + n + 1 <= m_total && repeat(n + 1);
        case 2:
            return above(n);
        default:
            return m_at % m_row == 0 && above(n * m_row);
        }
    }

    bool above(int n)
    {
        if (m_at < m_row || m_at + n > m_total)
        {
            return false;
        }

        for (; n > 0; --n, ++m_at)
        {
            m_pixels[std::size_t(m_at)] = m_pixels[std::size_t(m_at - m_row)];
        }

        return true;
    }

    bool repeat(int n)
    {
        std::uint32_t c = 0;

        if (m_s.size() < (m_bits == 24 ? 3u : 1u))
        {
            return false;
        }

        if (m_bits == 24)
        {
            c = colour();
        }
        else if (!named(byte(), &c))
        {
            return false;
        }

        std::fill_n(m_pixels.begin() + m_at, n, c);
        m_at += n;
        return true;
    }

    bool literal(int n)
    {
        if (m_s.size() < std::size_t(n * m_bits + 7) / 8)
        {
            return false;
        }

        if (m_bits == 24)
        {
            for (; n > 0; --n)
            {
                m_pixels[std::size_t(m_at++)] = colour();
            }

            return true;
        }

        std::uint32_t have = 0;
        int left = 0;

        for (; n > 0; --n)
        {
            if (left == 0)
            {
                have = byte();
                left = 8;
            }

            left -= m_bits;

            if (!named(have >> left & ((1u << m_bits) - 1), &m_pixels[std::size_t(m_at++)]))
            {
                return false;
            }
        }

        return (have & ((1u << left) - 1)) == 0;
    }

    std::string_view m_s;
    int m_width, m_height, m_bits = 0, m_row = 0, m_total = 0, m_at = 0;
    std::uint32_t m_tile = 0, m_colours = 0;
    bool m_any = false;
    std::array<std::uint32_t, 256> m_list{};
    std::array<std::uint32_t, RunTiles::kPixels> m_pixels{};
};

void draw(Picture& to, const Rect& r, const std::uint32_t* from)
{
    for (int y = r.y; y < r.y + r.height; ++y)
    {
        std::uint8_t* out = to.data() + std::ptrdiff_t(y) * to.stride() + r.x * 4;
        for (int x = 0; x < r.width; ++x, out += 4, ++from)
        {
            out[0] = std::uint8_t(*from);
            out[1] = std::uint8_t(*from >> 8);
            out[2] = std::uint8_t(*from >> 16);
            out[3] = 0xFF;
        }
    }
}

} // namespace

RunTilesDecoder::RunTilesDecoder() = default;
RunTilesDecoder::~RunTilesDecoder() = default;

ImagePtr RunTilesDecoder::decode(const Packet& p, std::string* err)
{
    const auto refuse = [&](const char* why)
    {
        *err = why;
        return nullptr;
    };

    if (!Codecs::validSize(p.width, p.height))
    {
        return refuse("a picture of an impossible size");
    }

    const bool same = m_picture && m_picture->width() == p.width && m_picture->height() == p.height;

    if (!same && !p.key)
    {
        return refuse("a key picture is needed first");
    }

    if (p.data.empty())
    {
        return p.key ? refuse("an empty key picture") : ImagePtr(m_picture);
    }

    // once to see that all of it holds, and once to draw it
    std::uint32_t tiles = 0;
    TileReader check(p.data, p.width, p.height);

    for (; !check.atEnd(); ++tiles)
    {
        if (!check.next())
        {
            return refuse("a damaged picture");
        }
    }

    if (p.key && tiles != check.count())
    {
        return refuse("a damaged picture");
    }

    // the last picture may still be on screen: draw on a copy unless nobody else has it
    if (!same)
    {
        m_picture = std::make_shared<Picture>(p.width, p.height);
    }
    else if (m_picture.use_count() > 1)
    {
        m_picture = std::make_shared<Picture>(*m_picture);
    }

    for (TileReader in(p.data, p.width, p.height); !in.atEnd() && in.next();)
    {
        draw(*m_picture, in.place(), in.pixels());
    }

    return m_picture;
}

} // namespace updraft::desk
