// +--------------------------------------------------------------------------------------------------+
// | File:        Resolution.h                                                                        |
// | Description: What a machine should do about a product: nothing, install, upgrade, downgrade or   |
// |              be blocked, and why.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Version.h"
#include "updraft/model/Export.h"

#include <optional>
#include <string>

namespace updraft
{

struct UPDRAFT_MODEL_EXPORT Resolution
{
    enum class Action
    {
        None,
        Install,
        Upgrade,
        Downgrade,
        Blocked
    };
    Action action = Action::None;
    std::optional<base::Version> target;
    std::string reason;
    bool needsPerson = false; // Blocked only because a person has to allow going back (StepBack.h)
};

} // namespace updraft
