// +--------------------------------------------------------------------------------------------------+
// | File:        Override.h                                                                          |
// | Description: Why a ring was signed although the plan did not allow it.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Export.h"

#include <string>
#include <vector>

namespace updraft::rollout
{

// Why a ring was signed although the plan did not allow it. It accepts the failures seen so far and no others.
struct UPDRAFT_ROLLOUT_EXPORT Override
{
    std::string reason;
    std::string phase;                 // what it overrode: halted, waiting or soaking
    std::vector<int> acceptedFailures; // per ring signed before this one
};

} // namespace updraft::rollout
