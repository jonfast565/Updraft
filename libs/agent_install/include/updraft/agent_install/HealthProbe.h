// +--------------------------------------------------------------------------------------------------+
// | File:        HealthProbe.h                                                                       |
// | Description: Whether a product works after its install: "" or why not.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/Export.h"

#include <atomic>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

// Whether a product works after its install: "" or why not. Both wait, so they run on a thread of the job, and end
// early once `stop` is set (nullopt: nobody knows).
class UPDRAFT_AGENT_INSTALL_EXPORT HealthProbe
{
public:
    static std::optional<std::string> command(const std::vector<std::string>& command, int timeoutMs,
                                              const std::atomic<bool>& stop);
    // One of Updraft's own services runs again from this folder, and stays up.
    static std::optional<std::string> service(const std::string& folder, const AgentConfig::OwnUpdates& limits,
                                              const std::atomic<bool>& stop);
};

} // namespace updraft::agent
