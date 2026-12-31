// +--------------------------------------------------------------------------------------------------+
// | File:        SettingValues.h                                                                     |
// | Description: What the agent does with each setting, read from the configuration it works with.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Json.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// What the agent does with each setting, read from the configuration it works with. So a window can say what is in
// force where nobody set anything, and no second list of defaults exists that could be wrong.
class UPDRAFT_AGENT_EXPORT SettingValues
{
public:
    // The settings this agent has, for a window; `own`: agent.json. Programs of another system are there only when the
    // file names them.
    static std::vector<std::string> paths(const base::Json& own);
    static bool known(const std::string& path);
    // As the file would have it; null = nothing is set, or there is only something when it is set (a schedule, a list
    // of products).
    static base::Json at(const AgentConfig& config, const std::string& path);

private:
    static bool elsewhere(const std::string& path);
};

} // namespace updraft::agent
