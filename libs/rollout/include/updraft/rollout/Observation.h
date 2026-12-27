// +--------------------------------------------------------------------------------------------------+
// | File:        Observation.h                                                                       |
// | Description: Everything the state machine judges by, at one moment of the fleet server's clock.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Answer.h"

#include <cstdint>
#include <vector>

namespace updraft::rollout
{

// Everything the state machine judges by, at one moment of the fleet server's clock.
struct UPDRAFT_ROLLOUT_EXPORT Observation
{
    base::TimePoint now{};
    std::int64_t mark = 0;          // the server's last report: a ring signed now starts after it
    std::vector<Answer> answers;    // at most one per machine
    std::vector<int> reach;         // per signed ring; -1 when nobody can know (an earlier policy percentage)
    bool reachEstimate = false;     // the newest ring's reach is a guess
    int already = 0;                // machines on the version that reported no install: no evidence either way
    std::vector<std::string> known; // command plans: the ids the server has
};

} // namespace updraft::rollout
