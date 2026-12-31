// +--------------------------------------------------------------------------------------------------+
// | File:        TerminalConfig.h                                                                    |
// | Description: A shell as the agent's own account, from signed terminal commands.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"

#include <string>

namespace updraft::agent
{

// A shell as the agent's own account, from signed terminal commands. Off until the owner turns it on, whatever else
// is on.
struct UPDRAFT_AGENT_CONFIG_EXPORT TerminalConfig
{
    bool enabled = false;
    int maxMinutes = 60; // the longest one session may last
    std::string shell;   // absolute path; "" = the account's login shell (Windows: PowerShell)
};

} // namespace updraft::agent
