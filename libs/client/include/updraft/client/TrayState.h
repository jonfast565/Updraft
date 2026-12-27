// +--------------------------------------------------------------------------------------------------+
// | File:        TrayState.h                                                                         |
// | Description: What the tray icon should show, from the agent's status and products.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/client/Export.h"

namespace updraft::client
{

// What the tray icon should show, from the agent's status and products.
enum class TrayState
{
    Offline,
    Idle,
    Checking,
    Working,
    UpdateAvailable,
    Error,
    Paused
};

} // namespace updraft::client
