#include "TileReader.h"

#include "updraft/desk/Rect.h"
#include "updraft/desk/RunTiles.h"

#include <algorithm>

namespace updraft::desk
{

bool TileReader::next()
{
    if (m_s.size() < 6)
    {
        return false;
    }

    const std::uint32_t tile = number(4);
    const std::uint32_t colours = number(2);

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

    const Rect rect = place();

    m_row = rect.width;
    m_total = rect.width * rect.height;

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

std::uint32_t TileReader::number(int bytes)
{
    std::uint32_t v = 0;

    for (int i = 0; i < bytes; ++i)
    {
        v |= byte() << (8 * i);
    }

    return v;
}

bool TileReader::step()
{
    if (m_s.empty())
    {
        return false;
    }

    const std::uint32_t currentByte = byte();
    const int n = int(currentByte & 63) + 1;
    switch (currentByte >> 6)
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

bool TileReader::above(int n)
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

bool TileReader::repeat(int n)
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

bool TileReader::literal(int n)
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

} // namespace updraft::desk
