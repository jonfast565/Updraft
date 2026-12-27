// +--------------------------------------------------------------------------------------------------+
// | File:        RingState.h                                                                         |
// | Description: One ring as the plan stands now.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Export.h"

#include <chrono>
#include <string>

namespace updraft::rollout
{

// One ring as the plan stands now.
struct UPDRAFT_ROLLOUT_EXPORT RingState
{
    enum class State
    {
        Planned,
        Next,
        Waiting,
        Soaking,
        Passed,
        Halted
    };
    State state = State::Planned;
    int healthy = 0;
    int failed = 0;
    int refused = 0;
    int waiting = 0;                // not answered, offline, running or unknown: never counted as healthy
    bool waitingEstimate = false;   // a policy percentage: about this many
    bool waitingKnown = true;       // false: an earlier policy percentage, whose size nobody can know
    std::chrono::seconds left{ 0 }; // while soaking

    int answers() const { return healthy + failed; }

    std::string stateText() const;
};

} // namespace updraft::rollout
