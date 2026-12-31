// +--------------------------------------------------------------------------------------------------+
// | File:        StartRepair.h                                                                       |
// | Description: Puts the state directory in order when the agent starts: jobs that were cut short,  |
// |              and work that isn't this machine's.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/state/StateDb.h"

namespace updraft::agent
{

class Voice;

// Puts the state directory in order when the agent starts: jobs that were cut short, and work that isn't this
// machine's.
class StartRepair
{
public:
    StartRepair(const AgentConfig& config, StateDb& db, Voice& voice)
        : m_config(config),
          m_db(db),
          m_voice(voice)
    {}

    void productRecords(); // one for each product of the settings
    void interruptedJobs();
    void originalsWork(); // of the VM this one is a copy of

private:
    const AgentConfig& m_config;
    StateDb& m_db;
    Voice& m_voice;
};

} // namespace updraft::agent
