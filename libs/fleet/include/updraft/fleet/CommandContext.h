// +--------------------------------------------------------------------------------------------------+
// | File:        CommandContext.h                                                                    |
// | Description: What an agent knows about itself when a command arrives.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/SerialsJson.h"

namespace updraft::fleet
{

// What an agent knows about itself when a command arrives.
struct UPDRAFT_FLEET_EXPORT CommandContext
{
    std::string machineId;
    std::vector<std::string> hostGroups;
    base::TimePoint now{};
    // already accepted here; commands two people signed are counted apart
    Serials serials;
    Serials serialsOfTwo;
    bool automation = false; // automation.enabled: its owner takes commands that automation signed
};

} // namespace updraft::fleet
