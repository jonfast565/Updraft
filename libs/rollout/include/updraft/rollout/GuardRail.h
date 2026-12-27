// +--------------------------------------------------------------------------------------------------+
// | File:        GuardRail.h                                                                         |
// | Description: When a ring counts as going wrong, and how many answers it takes to say anything at |
// |              all.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Export.h"

namespace updraft::rollout
{

// When a ring counts as going wrong, and how many answers it takes to say anything at all.
struct UPDRAFT_ROLLOUT_EXPORT GuardRail
{
    int maxFailurePercent = 10; // of the machines that answered; more than this halts the rollout
    int minResults = 3;         // fewer answers than this are not judged
};

} // namespace updraft::rollout
