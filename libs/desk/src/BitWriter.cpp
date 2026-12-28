#include "BitWriter.h"

#include <bit>

namespace updraft::desk
{

void BitWriter::bits(std::uint32_t value, int count)
{
    for (int i = count - 1; i >= 0; --i, ++m_bits)
    {
        if (m_bits % 8 == 0)
        {
            m_bytes.push_back('\0');
        }

        if ((value >> i) & 1)
        {
            m_bytes.back() = char(static_cast<unsigned char>(m_bytes.back()) | (0x80u >> (m_bits % 8)));
        }
    }
}

void BitWriter::ue(std::uint32_t value)
{
    const int length = std::bit_width(value + 1);

    bits(0, length - 1);
    bits(value + 1, length);
}

void BitWriter::stop()
{
    flag(true);
    align();
}

} // namespace updraft::desk
