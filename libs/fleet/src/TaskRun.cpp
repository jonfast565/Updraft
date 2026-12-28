#include "updraft/fleet/TaskRun.h"

#include <cstdio>

namespace updraft::fleet
{

using base::TimePoint;

std::string TaskRun::id(std::string_view task, TimePoint slot)
{
    std::string at = base::Time::toIso(slot);

    const auto matches = [](char c)
    {
        return c == '-' || c == ':';
    };

    std::erase_if(at, matches);
    return std::string(task) + "." + at;
}

std::string TaskRun::taskOf(std::string_view id)
{
    constexpr std::size_t kSlot = 17; // ".20261231T030000Z"

    if (id.size() <= kSlot)
    {
        return {};
    }

    const std::string_view tail = id.substr(id.size() - kSlot);
    for (std::size_t i = 0; i < kSlot; ++i)
    {
        const char c = tail[i];
        const bool ok = i == 0 ? c == '.' : i == 9 ? c == 'T' : i == 16 ? c == 'Z' : c >= '0' && c <= '9';
        if (!ok)
        {
            return {};
        }
    }

    return std::string(id.substr(0, id.size() - kSlot));
}

} // namespace updraft::fleet
