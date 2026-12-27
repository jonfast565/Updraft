#include "Fork.h"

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

void ForkWriter::flush(std::uint32_t count)
{
    m_crc16 = crc16(m_crc16, m_ring.data(), count);
    m_written = m_to && m_to->write(m_ring.data(), count);

    if (m_tick)
    {
        m_tick();
    }
}

bool ForkWriter::finish()
{
    if (const std::uint32_t rest = m_count % kRing; rest > 0 && m_written)
    {
        flush(rest);
    }

    return m_written && m_count == m_size;
}

std::uint16_t ForkWriter::crc16(std::uint16_t crc, const char* bytes, std::size_t count)
{
    static const std::vector<std::uint16_t> kTable = []
    {
        std::vector<std::uint16_t> table(256);

        for (unsigned i = 0; i < 256; ++i)
        {
            unsigned c = i;

            for (int bit = 0; bit < 8; ++bit)
            {
                c = c & 1 ? c >> 1 ^ 0xa001 : c >> 1;
            }

            table[i] = std::uint16_t(c);
        }

        return table;
    }();
    for (std::size_t i = 0; i < count; ++i)
    {
        crc = std::uint16_t(crc >> 8 ^ kTable[(crc ^ static_cast<unsigned char>(bytes[i])) & 0xff]);
    }

    return crc;
}

} // namespace updraft::legacy::stuffit
