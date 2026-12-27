// +--------------------------------------------------------------------------------------------------+
// | File:        Halt.h                                                                              |
// | Description: When a rollout was stopped, at which ring and why.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/rollout/Export.h"

#include <string>

namespace updraft::rollout
{

struct UPDRAFT_ROLLOUT_EXPORT Halt
{
    base::TimePoint at{};
    int ring = 0;
    std::string reason;
};

} // namespace updraft::rollout
