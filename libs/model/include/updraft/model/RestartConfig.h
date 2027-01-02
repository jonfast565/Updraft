// +--------------------------------------------------------------------------------------------------+
// | File:        RestartConfig.h                                                                     |
// | Description: Restarting this machine for a signed restart command.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/MaintenanceWindow.h"

namespace updraft
{

// Restarting this machine for a signed restart command. When, and how long the person at
// it may put it off, is the owner's alone; the command carries neither.
struct RestartConfig
{
    static constexpr int kMaxDeferHours = 7 * 24;
    bool enabled = false;
    int deferHours = 8;       // 0 = it cannot be put off
    int warnMinutes = 10;     // how long the last warning stands
    MaintenanceWindow window; // default: maintenance_window; without either, any time
};

} // namespace updraft
