#include "ForkWriter.h"

namespace updraft::legacy::stuffit
{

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
