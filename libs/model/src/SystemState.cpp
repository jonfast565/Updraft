#include "updraft/model/SystemState.h"

#include <algorithm>
#include <array>
#include <utility>

namespace updraft
{

namespace
{

constexpr std::array<std::pair<SystemState::Is, const char*>, 8> kStates
{
    {
        { SystemState::Is::InPlace, "in-place" },
        { SystemState::Is::Differs, "differs" },
        { SystemState::Is::Failed, "failed" },
        { SystemState::Is::ChangedBack, "changed-back" },
        { SystemState::Is::Elsewhere, "elsewhere" },
        { SystemState::Is::Impossible, "impossible" },
        { SystemState::Is::Restart, "restart" },
        { SystemState::Is::Unknown, "unknown" }
    }
};

}

const char* SystemState::word(Is is)
{
    auto matches = [is](const auto& s)
    {
        return s.first == is;
    };

    return std::find_if(kStates.begin(), kStates.end(), std::move(matches))->second;
}

std::optional<SystemState::Is> SystemState::of(std::string_view word)
{
    auto matches = [word](const auto& s)
    {
        return s.second == word;
    };

    const auto it = std::find_if(kStates.begin(), kStates.end(), std::move(matches));

    return it == kStates.end() ? std::nullopt : std::optional(it->first);
}

} // namespace updraft
