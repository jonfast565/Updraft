// +--------------------------------------------------------------------------------------------------+
// | File:        OsUpdatesConfig.h                                                                   |
// | Description: The operating system's own updates (macOS' softwareupdate, Windows Update, a Linux  |
// |              package manager's upgrade), when a signed command asks for them.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"

namespace updraft::agent
{

// The operating system's own updates (macOS' softwareupdate, Windows Update, a Linux package manager's upgrade),
// when a signed command asks for them. It never restarts the machine; that is `restart`.
struct UPDRAFT_AGENT_CONFIG_EXPORT OsUpdatesConfig
{
    bool enabled = false;
    int timeoutMinutes = 120;
    bool hold = false;    // commands may keep Windows updates away: its own yes, it leaves the machine without fixes
    int maxHoldDays = 35; // the longest one hold may last
};

} // namespace updraft::agent
