// +--------------------------------------------------------------------------------------------------+
// | File:        DownloadsConfig.h                                                                   |
// | Description: Files sent for in signed fetch commands (ISOs, disk images).                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Files sent for in signed fetch commands (ISOs, disk images). Off until the owner turns it on and names the hosts;
// a command only names the file, its hash and size, never where it goes.
struct UPDRAFT_AGENT_CONFIG_EXPORT DownloadsConfig
{
    bool enabled = false;
    std::string dir;                // absolute; "" = <state_dir>/downloads
    std::vector<std::string> hosts; // host names a fetch (and every redirect) may use (lower case, ASCII)
    int maxGib = 64;                // a larger file is refused
};

} // namespace updraft::agent
