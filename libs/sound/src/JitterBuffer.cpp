#include "updraft/sound/JitterBuffer.h"

#include <algorithm>
#include <utility>

namespace updraft::sound
{

void JitterBuffer::clear()
{
    *this = {};
}

void JitterBuffer::push(std::uint32_t number, std::string data)
{
    constexpr std::uint32_t kFar = 1000; // 20 seconds: another count, not a gap

    if (m_began && number < m_next && m_next - number < kFar)
    {
        return; // too late
    }

    if (m_began && (number < m_next || number - m_next > kFar))
    {
        m_waiting.clear();
        m_began = false;
        m_filling = true;
    }

    m_waiting.insert_or_assign(number, std::move(data));

    while (m_waiting.size() > kMost + kSpare)
    {
        m_waiting.erase(m_waiting.begin());
    }
}

void JitterBuffer::begin()
{
    m_filling = false;
    m_began = true;
    m_next = m_waiting.begin()->first;
}

JitterBuffer::Next JitterBuffer::pull()
{
    constexpr int kAllWell = 500; // 10 seconds

    if (m_filling && m_waiting.size() >= m_target)
    {
        begin();
    }

    if (m_filling)
    {
        return {};
    }

    if (m_waiting.empty())
    {
        m_filling = true;
        m_fine = 0;
        m_target = std::min(m_target + 1, kMost);
        return {};
    }

    if (++m_fine >= kAllWell)
    {
        m_fine = 0;
        m_target = std::max(m_target - 1, kFewest);
    }

    catchUp();

    const auto first = m_waiting.begin();

    if (first->first != m_next)
    {
        ++m_next;
        return { What::Lost, {} };
    }

    Next next
    {
        What::Packet,
        std::move(first->second)
    };

    m_waiting.erase(first);
    ++m_next;
    return next;
}

// The two computers' clocks differ a little, and after a stop of the network all of it comes at once.
void JitterBuffer::catchUp()
{
    constexpr int kPatience = 25;              // half a second
    constexpr std::uint32_t kWorthFilling = 3; // a longer gap is jumped over

    m_tooMany = m_waiting.size() > m_target + kSpare ? m_tooMany + 1 : 0;

    if (m_tooMany >= kPatience)
    {
        while (m_waiting.size() > m_target)
        {
            m_waiting.erase(m_waiting.begin());
        }

        m_tooMany = 0;
        m_next = m_waiting.begin()->first;
    }

    if (m_waiting.begin()->first - m_next > kWorthFilling)
    {
        m_next = m_waiting.begin()->first;
    }
}

} // namespace updraft::sound
