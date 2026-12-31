// +--------------------------------------------------------------------------------------------------+
// | File:        AgentRig.h                                                                          |
// | Description: An agent's terminal broker on a test relay, with what it reported and noted down.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Rig.h"
#include "Shells.h"
#include "updraft/agent_sessions/TerminalBroker.h"

#include <cmath>
#include <map>

using namespace termtest;
using namespace updraft::agent;

struct AgentRig : Rig
{
    std::map<std::string, std::string> results;
    std::string history;
    std::string notices;
    AgentConfig::Terminal config
    {
        true,
        60,
        {}
    };
    bool twoPeople = false;
    std::string reportUrl = "http://127.0.0.1:1/v1/report";
    std::unique_ptr<MachineIdentity> me;
    std::unique_ptr<TerminalBroker> broker;

    AgentRig() { config.shell = Shells::forAgent(home.path()); }

    void make(bool canJoin = true);

    fleet::Command command() const;

    std::string answer(const fleet::ApprovedBy& by = {})
    {
        make();
        return broker->start(command(), by);
    }
};
