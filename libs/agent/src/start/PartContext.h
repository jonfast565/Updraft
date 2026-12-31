// +--------------------------------------------------------------------------------------------------+
// | File:        PartContext.h                                                                       |
// | Description: What every part that does the fleet's work is started with.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../fleet/CommandResults.h"
#include "../fleet/FleetLink.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent/WorkControl.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_run/CommandReports.h"
#include "updraft/io/Scheduler.h"
#include "updraft/state/StateDb.h"

#include <memory>

namespace updraft::agent
{

// What every part that does the fleet's work is started with. It lives as long as the agent, so parts keep references
// to it.
struct PartContext
{
    AgentConfig& config;
    StateDb& db;
    Voice& voice;
    io::Scheduler& scheduler;
    FleetLink& link;
    CommandResults& results;
    const std::unique_ptr<CommandReports>& told; // what the fleet hears of its commands
    const std::unique_ptr<WorkControl>& work;
};

} // namespace updraft::agent
