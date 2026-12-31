// +--------------------------------------------------------------------------------------------------+
// | File:        Gate.h                                                                              |
// | Description: The system package settings of a test's machine, together with the packages granted |
// |              to it.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"

#include <cstdlib>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

struct Gate : OsPackagesConfig
{
    std::vector<std::string> granted;
};
