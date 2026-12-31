// +--------------------------------------------------------------------------------------------------+
// | File:        WorkTable.h                                                                         |
// | Description: The one list of the work that can be stopped, paused or resumed.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Voice.h"
#include "updraft/agent/WorkControl.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/io/Scheduler.h"

#include <memory>

namespace updraft::agent
{

class CommandResults;
class FleetLink;
struct RunningParts;

// The one list of the work that can be stopped, paused or resumed.
class WorkTable
{
public:
    struct Around
    {
        const AgentConfig& config;
        Voice& voice;
        io::Scheduler& scheduler;
        FleetLink& link;
        CommandResults& results;
        const std::unique_ptr<InstallDesk>& installs;
        const RunningParts& parts;
    };

    static std::unique_ptr<WorkControl> make(const Around& around);
};

} // namespace updraft::agent
