// +--------------------------------------------------------------------------------------------------+
// | File:        Reboot.h                                                                            |
// | Description: Restarts the machine through its own tool.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Restarts the machine through its own tool.
class UPDRAFT_AGENT_EXPORT Reboot
{
public:
    static std::vector<std::string> command(); // absolute program and arguments
    static bool wanted();     // the system says that an update waits for a restart; where it can't say so, never
    static std::string run(); // "" when the tool took it, else what it said
};

} // namespace updraft::agent
