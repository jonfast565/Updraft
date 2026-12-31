// +--------------------------------------------------------------------------------------------------+
// | File:        OsPackagesConfig.h                                                                  |
// | Description: OS packages (apt, dnf, zypper, brew, winget, pkgman), installed as this agent's     |
// |              user (root for the system package managers).                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"

#include <string>

namespace updraft::agent
{

// OS packages (apt, dnf, zypper, brew, winget, pkgman), installed as this agent's user (root for the system package
// managers). Only those the catalogue has a grant for.
struct UPDRAFT_AGENT_CONFIG_EXPORT OsPackagesConfig
{
    bool enabled = true;
    std::string manager = "auto"; // auto | apt | dnf | yum | zypper | brew | winget | pkgman
    bool remove = true;
    bool upgrade = false; // upgrading everything needs its own yes: it goes past the grants
    int timeoutMinutes = 30;
};

} // namespace updraft::agent
