// +--------------------------------------------------------------------------------------------------+
// | File:        PoolState.h                                                                         |
// | Description: What is kept of a pool beside its VMs.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/build_pool/Export.h"

#include <cstdint>
#include <string>

namespace updraft::build_pool
{

// What is kept of a pool beside its VMs.
struct UPDRAFT_BUILD_POOL_EXPORT PoolState
{
    bool paused = false;   // by a person
    std::string stopped;   // the code of the failure that stopped it; "" = it goes on
    int failedInRow = 0;   // since a job was done last
    int away = 0;          // how often in a row GitHub could not be reached: no failure of the pool's
    std::int64_t done = 0; // jobs
    std::int64_t failed = 0;
    std::string lastFailure; // its code: copy, start, guest-silent, registration, handover, runner-ended, overran
    base::TimePoint failedAt{};

    static constexpr int kFailuresToStop = 3;
};

} // namespace updraft::build_pool
