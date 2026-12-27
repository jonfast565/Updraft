// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutView.h                                                                       |
// | Description: One plan as it is shown: the plan, what the state machine says, or why it can't say |
// |              anything.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Judge.h"
#include "updraft/rollout/Plan.h"
#include "updraft/rollout/Verdict.h"

#include <QString>

#include <optional>

namespace updraft::fleet_ui
{

// One plan as it is shown: the plan, what the state machine says, or why it can't say anything.
struct RolloutView
{
    rollout::Plan plan;
    std::optional<rollout::Observation> seen;
    QString problem; // no judgement possible: not connected, another server, an old server

    std::optional<rollout::Verdict> verdict() const
    {
        return seen ? std::optional(rollout::Judge::evaluate(plan, *seen)) : std::nullopt;
    }
};

} // namespace updraft::fleet_ui
