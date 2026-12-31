// +--------------------------------------------------------------------------------------------------+
// | File:        CommandResults.h                                                                    |
// | Description: Tells the fleet what became of a command, and whether more will follow.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/fleet/ApprovedBy.h"

#include <memory>
#include <string>

namespace updraft::agent
{

class FleetLink;
class InstallDesk;

// Tells the fleet what became of a command, and whether more will follow.
class CommandResults
{
public:
    CommandResults(const AgentConfig& config, FleetLink& link, const std::unique_ptr<InstallDesk>& installs)
        : m_config(config),
          m_link(link),
          m_installs(installs)
    {}

    // It is queued: FleetLink::flushSoon sends it.
    void tell(const std::string& commandId, const std::string& outcome, const std::string& code,
              const fleet::ApprovedBy& by = {});

private:
    bool streamsLog(const std::string& commandId) const; // an install whose log ends the command's output

    const AgentConfig& m_config;
    FleetLink& m_link;
    const std::unique_ptr<InstallDesk>& m_installs;
};

} // namespace updraft::agent
