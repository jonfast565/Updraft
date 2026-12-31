// +--------------------------------------------------------------------------------------------------+
// | File:        MachineCopyMachine.h                                                                |
// | Description: A machine's settings file and state folder, started on given hardware to see        |
// |              whether it was copied.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "updraft/agent_config/AgentConfig.h"

using namespace updraft::agent;
using namespace updraft;

struct MachineCopyMachine
{
    test::TempDir dir;
    std::vector<std::string> said;
    std::string file = dir.path() + "/agent.json";
    std::string state = dir.path() + "/state";

    explicit MachineCopyMachine(const std::string& more = {});

    AgentConfig start(const std::string& hardware, bool starting = true);
};
