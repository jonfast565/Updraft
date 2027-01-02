#include "LiveChannelAsks.h"

#include <algorithm>

std::chrono::seconds LiveChannelAsks::take(const std::string& machine, TimePoint now)
{
    clear(now);

    const auto before = m_last.find(machine);
    const auto since =
        before == m_last.end() ? kOften : std::chrono::ceil<std::chrono::seconds>(now - before->second.at);

    m_last[machine] = { now, std::max(since, kOften) };
    return std::clamp(std::chrono::seconds((m_last.size() + kASecond - 1) / kASecond), kOften, kSeldom);
}

// A few may get lost, and after a check it takes a little longer.
bool LiveChannelAsks::has(const std::string& machine, TimePoint now) const
{
    constexpr std::chrono::seconds kLate{ 15 };
    const auto last = m_last.find(machine);

    return last != m_last.end() && now - last->second.at < std::min(3 * last->second.before + kLate, kGone);
}

void LiveChannelAsks::clear(TimePoint now)
{
    if (now - m_cleared < std::chrono::minutes(1) && now >= m_cleared)
    {
        return;
    }

    const auto gone = [now](const auto& one)
    {
        return now - one.second.at > kGone;
    };

    std::erase_if(m_last, gone);
    m_cleared = now;
}
