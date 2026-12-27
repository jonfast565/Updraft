// +--------------------------------------------------------------------------------------------------+
// | File:        Ring.h                                                                              |
// | Description: One step of a rollout: the machines it reaches, how long they must look healthy and |
// |              the limits that halt it.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Export.h"
#include "updraft/rollout/GuardRail.h"
#include "updraft/rollout/RingTarget.h"

namespace updraft::rollout
{

struct UPDRAFT_ROLLOUT_EXPORT Ring
{
    RingTarget target;
    int soakMinutes = 240; // how long it must look healthy, counted from the answer that reached minResults
    GuardRail guard;
};

} // namespace updraft::rollout
