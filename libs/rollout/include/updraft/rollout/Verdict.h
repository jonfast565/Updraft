// +--------------------------------------------------------------------------------------------------+
// | File:        Verdict.h                                                                           |
// | Description: What a rollout plan comes to now: its phase, the ring that may be approved next and |
// |              why.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Phase.h"
#include "updraft/rollout/RingState.h"

#include <chrono>
#include <vector>

namespace updraft::rollout
{

struct UPDRAFT_ROLLOUT_EXPORT Verdict
{
    Phase phase = Phase::Ready;
    int current = -1;   // the newest signed ring; -1 before the first
    int next = -1;      // the ring that could be signed next; -1 when there is none
    std::string reason; // one or two sentences for a person
    int haltedRing = -1;
    bool newHalt = false;           // the plan does not record this halt yet
    std::chrono::seconds left{ 0 }; // while soaking
    std::vector<RingState> rings;   // one per ring of the plan

    bool canApprove() const { return phase == Phase::Ready && next >= 0; }

    bool canOverride() const
    {
        return next > 0 && (phase == Phase::Halted || phase == Phase::Waiting || phase == Phase::Soaking);
    }

    std::vector<int> failures() const; // per signed ring: what an override would accept
    std::string phaseName() const;     // "ready", "waiting", "soaking", "halted", "done"
    std::string phaseText() const;     // "Ready for ring 2", "Halted", ...
};

} // namespace updraft::rollout
