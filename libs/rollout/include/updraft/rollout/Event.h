// +--------------------------------------------------------------------------------------------------+
// | File:        Event.h                                                                             |
// | Description: One dated line of text in a rollout plan's history.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/rollout/Export.h"

#include <string>

namespace updraft::rollout
{

struct UPDRAFT_ROLLOUT_EXPORT Event
{
    base::TimePoint at{};
    std::string text;
};

} // namespace updraft::rollout
