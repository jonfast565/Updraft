#include "updraft/agent_install/InstallQueue.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

bool InstallQueue::any(const Which& which) const
{
    return std::ranges::any_of(m_waiting, which);
}

void InstallQueue::drop(const Which& which)
{
    std::erase_if(m_waiting, which);
}

InstallSpec* InstallQueue::find(const std::string& logId)
{
    const auto hasLogId = [&](const InstallSpec& s)
    {
        return s.logId == logId;
    };

    const auto it = std::ranges::find_if(m_waiting, hasLogId);

    return it == m_waiting.end() ? nullptr : &*it;
}

int InstallQueue::ready() const
{
    const auto isReady = [](const InstallSpec& s)
    {
        return !s.held;
    };

    return int(std::ranges::count_if(m_waiting, isReady));
}

std::optional<InstallSpec> InstallQueue::takeFirst()
{
    const auto isReady = [](const InstallSpec& s)
    {
        return !s.held;
    };

    const auto next = std::ranges::find_if(m_waiting, isReady);

    if (next == m_waiting.end())
    {
        return std::nullopt;
    }

    InstallSpec spec = std::move(*next);

    m_waiting.erase(next);
    return spec;
}

} // namespace updraft::agent
