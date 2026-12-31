// +--------------------------------------------------------------------------------------------------+
// | File:        OwnUpdatesConfig.h                                                                  |
// | Description: The agent's own updates, from the package `updraft` a person granted (OwnUpdate).   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"

#include <string>

namespace updraft::agent
{

// The agent's own updates, from the package `updraft` a person granted (OwnUpdate).
struct UPDRAFT_AGENT_CONFIG_EXPORT OwnUpdatesConfig
{
    bool enabled = true;
    std::string dir;        // tests: where it is installed; "" = where the running program is
    std::string installer;  // tests: stands in for Windows Installer
    int confirmMs = 30000;  // how long a new version stays up before it counts as working
    int timeoutMs = 180000; // how long the helper waits for that before it puts the old version back
};

} // namespace updraft::agent
