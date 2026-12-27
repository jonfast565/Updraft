#include "BitReader.h"

#include <cstdint>

namespace updraft::base
{

void BitReader::add(std::uint32_t digit)
{
    m_acc = (m_acc << m_bits) | digit;
    m_have += m_bits;

    if (m_have < 8)
    {
        return;
    }

    m_have -= 8;
    m_out += char((m_acc >> m_have) & 0xff);
    m_acc &= (1u << m_have) - 1;
}

} // namespace updraft::base
