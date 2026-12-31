// +--------------------------------------------------------------------------------------------------+
// | File:        ManageConfig.h                                                                      |
// | Description: This machine's services, processes and log for the console, from signed manage      |
// |              commands.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"

namespace updraft::agent
{

// This machine's services, processes and log for the console, from signed manage commands. Off until the owner
// turns it on.
struct UPDRAFT_AGENT_CONFIG_EXPORT ManageConfig
{
    bool enabled = false;
    bool control = false; // also start, stop and end them, not only look
    int maxMinutes = 60;
};

} // namespace updraft::agent
