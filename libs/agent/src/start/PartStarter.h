// +--------------------------------------------------------------------------------------------------+
// | File:        PartStarter.h                                                                       |
// | Description: Starts the RunningParts, each with its own class, and ends them.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "RunningParts.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/MachineAccess.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent/WorkControl.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/SelfUpdate.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Reactor.h"
#include "updraft/io/Scheduler.h"
#include "updraft/state/StateDb.h"

#include <memory>

namespace updraft::agent
{

class FleetSide;

// Starts the RunningParts, each with its own class, and ends them. The order matters both ways: a part is started after
// what it uses, and those with threads or programs of their own end while everything they talk to is still there.
class PartStarter
{
public:
    struct Around
    {
        AgentConfig& config;
        StateDb& db;
        Voice& voice;
        io::Scheduler& scheduler;
        io::Reactor* reactor;
        io::HttpClient& http;
        const MachineAccess& access;
        TrustKeeper& trust;
        SoftwareDesk& software;
        SelfUpdate& selfUpdate;
        FleetSide& fleet;
        const std::unique_ptr<Catalogue>& catalogue;
        const std::unique_ptr<PolicyDesk>& policy;
        const std::unique_ptr<ReleaseDesk>& releases;
        const std::unique_ptr<WorkControl>& work;
    };

    PartStarter(const Around& around, RunningParts& parts); // fetches are there from now on
    ~PartStarter();                                         // the parts that only wait
    PartStarter(const PartStarter&) = delete;
    PartStarter& operator=(const PartStarter&) = delete;

    void prepare(); // what others report to, and scripts
    void start();
    void end(); // the parts that do something by themselves

private:
    void startPersonal(); // accounts and self-service

    const Around m_around;
    RunningParts& m_parts;
    PartContext m_context; // the parts keep references to it
};

} // namespace updraft::agent
