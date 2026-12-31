#include "ArithmeticDecoder.h"

#include "Model.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <new>

namespace updraft::legacy::stuffit
{

int ArithmeticDecoder::symbol(Model& m)
{
    const std::uint32_t part = m_range / std::uint32_t(m.m_total);
    const std::uint32_t wanted = m_code / part;
    std::uint32_t below = 0;
    std::size_t s = 0;

    for (; s + 1 < m.m_counts.size() && below + std::uint32_t(m.m_counts[s]) <= wanted; ++s)
    {
        below += std::uint32_t(m.m_counts[s]);
    }

    m_code -= part * below;
    m_range = s + 1 == m.m_counts.size() ? m_range - part * below : part * std::uint32_t(m.m_counts[s]);

    for (; m_range <= kHalf; m_range <<= 1)
    {
        m_code = m_code << 1 | m_in.highBit();
    }

    m.count(s);
    return int(s);
}

std::uint32_t ArithmeticDecoder::bits(Model& m, int count)
{
    std::uint32_t v = 0;

    for (int i = 0; i < count; ++i)
    {
        v |= std::uint32_t(symbol(m)) << i;
    }

    return v;
}

} // namespace updraft::legacy::stuffit
