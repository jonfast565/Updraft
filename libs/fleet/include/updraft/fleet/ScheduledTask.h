// +--------------------------------------------------------------------------------------------------+
// | File:        ScheduledTask.h                                                                     |
// | Description: A script that a signed command left on this machine to run at its times.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Script.h"
#include "updraft/fleet/TaskSchedule.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::fleet
{

// A script that a signed command left on this machine to run at its times.
struct UPDRAFT_FLEET_EXPORT ScheduledTask
{
    std::string id;                    // of the command
    std::vector<std::string> accounts; // who signed it, asked again before every run
    bool needsTwo = false;
    Script script;
    TaskSchedule schedule;
    base::TimePoint issued{};
    std::optional<base::TimePoint> last; // the slot it ran for, written before it starts: no slot runs twice
    bool paused = false;

    std::optional<base::TimePoint> due(base::TimePoint now) const; // the slot to run now
    bool over(base::TimePoint now) const;                          // it will never run again
};

} // namespace updraft::fleet
