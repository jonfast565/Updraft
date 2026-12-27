// +--------------------------------------------------------------------------------------------------+
// | File:        ApprovedRing.h                                                                      |
// | Description: What a rollout plan records about a ring a person approved: when, the policy or     |
// |              commands sent, and any override.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/rollout/Export.h"
#include "updraft/rollout/Override.h"
#include "updraft/rollout/Send.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace updraft::rollout
{

struct UPDRAFT_ROLLOUT_EXPORT ApprovedRing
{
    base::TimePoint at{};          // the fleet server's clock, like every time in a plan
    std::int64_t mark = 0;         // version plans: the server's last report when this ring was signed
    std::int64_t policySerial = 0; // version plans: the policy that carried it
    std::vector<Send> sends;       // command plans; none when the ring added nobody
    std::optional<Override> override;
};

} // namespace updraft::rollout
