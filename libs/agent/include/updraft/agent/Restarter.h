// +--------------------------------------------------------------------------------------------------+
// | File:        Restarter.h                                                                         |
// | Description: How this machine is restarted, and as whom the agent runs: tests replace it, so     |
// |              none ever restarts one.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Reboot.h"
#include "updraft/agent_work/PackageRunner.h"
#include "updraft/machine_facts/ThisBoot.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// How this machine is restarted, and as whom the agent runs: tests replace it, so none ever restarts one.
struct Restarter
{
    std::function<std::string()> restart = &Reboot::run;
    std::function<BootMark()> boot = &ThisBoot::now;
    bool root = PackageRunner::isRoot();
};

} // namespace updraft::agent
