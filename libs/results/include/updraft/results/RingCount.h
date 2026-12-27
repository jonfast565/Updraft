// +--------------------------------------------------------------------------------------------------+
// | File:        RingCount.h                                                                         |
// | Description: A ring's counts exactly as rollout::Judge has them: the page that judges the        |
// |              rollout and this one never disagree.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Export.h"

#include <string>

namespace updraft::results
{

// A ring's counts exactly as rollout::Judge has them: the page that judges the rollout and this one never disagree.
struct UPDRAFT_RESULTS_EXPORT RingCount
{
    std::string name;
    int healthy = 0;
    int failed = 0;
    int refused = 0;
    int waiting = 0;
    bool waitingEstimate = false;
    bool waitingKnown = true;
    int unnamed = 0;          // of the waiting ones, those that have no row
    std::string text() const; // "Ring 1 (5%): 3 healthy, 1 failed, 0 refused, 2 waiting"
};

} // namespace updraft::results
