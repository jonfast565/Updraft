// +--------------------------------------------------------------------------------------------------+
// | File:        CommandTable.h                                                                      |
// | Description: The one table of what this agent obeys.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandDesk.h"
#include "updraft/agent/CommandHost.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent/WorkControl.h"
#include "updraft/agent_config/AgentConfig.h"

namespace updraft::agent
{

struct RunningParts;

// The one table of what this agent obeys. Commands come to the desk only from the CommandInbox, which has them checked.
class CommandTable
{
public:
    struct Around
    {
        const AgentConfig& config;
        Voice& voice;
        CommandHost& host;
        WorkControl& work;
        const RunningParts& parts;
        const TrustKeeper& trust;
    };

    static void fill(CommandDesk& desk, const Around& around);
};

} // namespace updraft::agent
