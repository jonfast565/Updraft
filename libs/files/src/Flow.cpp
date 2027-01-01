#include "updraft/files/Flow.h"

#include <algorithm>

namespace updraft::files
{

namespace
{

constexpr std::uint64_t kQuick = 400; // milliseconds
constexpr std::uint64_t kSlow = 1500;

} // namespace

void Flow::sent(std::uint64_t bytes, std::uint64_t ms)
{
    m_sent += bytes;
    m_full = m_full || !room();

    if (m_mark == 0)
    {
        m_mark = m_sent;
        m_since = ms;
    }
}

bool Flow::acked(std::uint64_t total, std::uint64_t ms)
{
    if (total < m_acked || total > m_sent)
    {
        return false;
    }

    m_acked = total;

    if (m_mark == 0 || total < m_mark)
    {
        return true;
    }

    const std::uint64_t took = ms - std::min(ms, m_since);
    if (took > kSlow)
    {
        m_window = std::max(kLeast, m_window / 2);
    }
    else if (took < kQuick && m_full)
    {
        m_window = std::min(kMost, m_window * 2);
    }

    m_mark = 0;
    m_full = false;
    return true;
}

} // namespace updraft::files
