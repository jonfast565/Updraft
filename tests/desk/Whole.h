// +--------------------------------------------------------------------------------------------------+
// | File:        Whole.h                                                                             |
// | Description: Unattended screen sharing end to end: the agent's broker, its desk helper and the   |
// |              console's side of the session.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Rig.h"
#include "support/Operator.h"
#include "support/TempDir.h"
#include "updraft/agent/DeskEndpoint.h"
#include "updraft/agent_sessions/DeskBroker.h"
#include "updraft/desk_helper/DeskHelper.h"

using namespace desktest;

struct Whole
{
    Rig rig; // the console's side, the relay and the made-up screen
    test::TempDir dir;
    test::Operator alex
    {
        "Alex from IT",
        { "desktop" }
    };
    std::unique_ptr<agent::MachineIdentity> me;
    std::unique_ptr<agent::DeskBroker> broker;
    std::unique_ptr<agent::DeskEndpoint> socket;
    std::unique_ptr<desk_helper::DeskHelper> helper;
    std::pair<std::string, std::string> result;
    std::string history;
    fleet::Command command;
    int locks = 0;
    int left = 0;
    bool system = true;

    Whole();

    std::string name() const { return dir.filePath("a"); }

    std::string start(const std::string& pass);

    void ask();

    void live();
};
