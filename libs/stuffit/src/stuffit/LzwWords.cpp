// Methods 0 to 3, from StuffIt 1.5 and earlier: https://github.com/mietek/theunarchiver/wiki/StuffItSpecs
#include "LzwWords.h"

#include "ForkWriter.h"

namespace updraft::legacy::stuffit
{

bool LzwWords::take(int code, ForkWriter& out)
{
    const bool fresh =
        code == m_count && m_previous >= 0; // the one that would be learnt now: the previous and its own first byte

    if (code == kClear || (code >= m_count && !fresh))
    {
        return false;
    }

    m_word.clear();

    if (fresh)
    {
        m_word.push_back(m_first);
    }

    int at = fresh ? m_previous : code;

    for (; at > kClear; at = m_before[std::size_t(at)])
    {
        m_word.push_back(m_last[std::size_t(at)]);
    }

    m_first = static_cast<unsigned char>(at);
    m_word.push_back(m_first);

    for (std::size_t i = m_word.size(); i-- > 0;)
    {
        out.put(m_word[i]);
    }

    if (m_previous >= 0)
    {
        learn();
    }

    m_previous = code;
    return true;
}

void LzwWords::learn()
{
    if (m_count == 1 << kMostBits)
    {
        return;
    }

    m_before[std::size_t(m_count)] = std::uint16_t(m_previous);
    m_last[std::size_t(m_count)] = m_first;

    if (++m_count == 1 << m_bits && m_bits < kMostBits)
    {
        ++m_bits;
    }
}

} // namespace updraft::legacy::stuffit
