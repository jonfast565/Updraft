// +--------------------------------------------------------------------------------------------------+
// | File:        AgentRig.h                                                                          |
// | Description: An agent's manage broker on a test relay, with what it reported and noted down.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Rig.h"
#include "support/TempDir.h"
#include "updraft/agent_sessions/ManageBroker.h"

#include <cmath>
#include <map>

using namespace managetest;
using namespace updraft::agent;

struct AgentRig : Rig
{
    static inline const fleet::ApprovedBy kJon
    {
        {
            { "jon", "Jon", std::string(64, '0') }
        }
    };

    test::TempDir home;
    std::map<std::string, std::string> results;
    std::string history;
    std::string notices;
    AgentConfig::Manage config
    {
        true,
        true,
        60
    };
    bool twoPeople = false;
    bool control = true;
    std::string reportUrl = "http://127.0.0.1:1/v1/report";
    std::unique_ptr<MachineIdentity> me;
    std::unique_ptr<ManageBroker> broker;

    void make();

    fleet::Command command() const;

    std::string begin()
    {
        make();
        return broker->start(command(), kJon);
    }
};
