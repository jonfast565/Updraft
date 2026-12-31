// +--------------------------------------------------------------------------------------------------+
// | File:        RestartConfig.h                                                                     |
// | Description: Restarting this machine for a signed restart command (machine-wide agents only).    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"
#include "updraft/model/MaintenanceWindow.h"

namespace updraft::agent
{

// Restarting this machine for a signed restart command (machine-wide agents only). When, and how long the person at
// it may put it off, is the owner's alone; the command carries neither.
struct UPDRAFT_AGENT_CONFIG_EXPORT RestartConfig
{
    static constexpr int kMaxDeferHours = 7 * 24;
    bool enabled = false;
    int deferHours = 8;       // 0 = it cannot be put off
    int warnMinutes = 10;     // how long the last warning stands
    MaintenanceWindow window; // default: maintenance_window; without either, any time
};

} // namespace updraft::agent
