#include "PackedFork.h"

#include <algorithm>

namespace updraft::legacy::stuffit
{

PackedFork::PackedFork(Stream& from, std::uint32_t size, const Tick& tick)
    : m_from(from),
      m_tick(tick),
      m_left(size),
      m_block(32 * 1024)
{}

bool PackedFork::fill()
{
    const std::ptrdiff_t n =
        m_left > 0 ? m_from.read(m_block.data(), std::min<std::size_t>(m_left, m_block.size())) : 0;

    if (n <= 0)
    {
        return m_ok = false;
    }

    m_left -= std::uint32_t(n);
    m_at = 0;
    m_end = std::size_t(n);

    if (m_tick)
    {
        m_tick();
    }

    return true;
}

unsigned PackedFork::byte()
{
    if (m_at == m_end && !fill())
    {
        return 0;
    }

    return static_cast<unsigned char>(m_block[m_at++]);
}

unsigned PackedFork::lowBit()
{
    if (m_bits == 0)
    {
        m_byte = byte();
        m_bits = 8;
    }

    const unsigned bit = m_byte & 1;

    m_byte >>= 1;
    --m_bits;
    return bit;
}

unsigned PackedFork::highBit()
{
    if (m_bits == 0)
    {
        m_byte = byte();
        m_bits = 8;
    }

    return m_byte >> --m_bits & 1;
}

std::uint32_t PackedFork::lowBits(int count)
{
    std::uint32_t v = 0;

    for (int i = 0; i < count; ++i)
    {
        v |= std::uint32_t(lowBit()) << i;
    }

    return v;
}

bool PackedFork::skipRest()
{
    m_at = m_end;

    while (m_left > 0 && fill())
    {
        m_at = m_end;
    }

    return m_left == 0;
}

} // namespace updraft::legacy::stuffit
