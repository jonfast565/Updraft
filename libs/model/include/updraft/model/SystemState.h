// +--------------------------------------------------------------------------------------------------+
// | File:        SystemState.h                                                                       |
// | Description: How one of them stands.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

// How one of them stands. Unknown is never InPlace.
struct UPDRAFT_MODEL_EXPORT SystemState
{
    enum class Is
    {
        InPlace,
        Differs,
        Failed,
        ChangedBack,
        Elsewhere,
        Impossible,
        Restart,
        Unknown
    };
    Is is = Is::Unknown;
    std::string why;                // a short code or the tool's own words, never a value
    static const char* word(Is is); // "in-place", "differs", ... as it is reported
    static std::optional<Is> of(std::string_view word);
    bool operator==(const SystemState&) const = default;
};

} // namespace updraft
