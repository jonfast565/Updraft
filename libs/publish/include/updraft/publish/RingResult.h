// +--------------------------------------------------------------------------------------------------+
// | File:        RingResult.h                                                                        |
// | Description: An approved ring, ready to be written and sent.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/publish/Export.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/publish/PolicyFile.h"
#include "updraft/rollout/Plan.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::publish
{

// An approved ring, ready to be written and sent.
struct UPDRAFT_PUBLISH_EXPORT RingResult
{
    rollout::Plan plan;                   // with the ring recorded; save it before sending the commands
    std::optional<PolicyFile> policy;     // version plans
    std::optional<PolicyChanges> changes; // version plans: what makes that policy of the one before
    std::vector<std::string> envelopes;   // command plans, in the order of the ring's sends; none when it adds nobody
    std::string error;                    // why nothing was approved ("" = approved)

    bool ok() const { return error.empty(); }
};

} // namespace updraft::publish
