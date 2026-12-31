// +--------------------------------------------------------------------------------------------------+
// | File:        InstallWork.h                                                                       |
// | Description: A copy of what the thread that installs a package needs: it shares nothing with the |
// |              agent but the two flags.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/base/Json.h"
#include "updraft/model/InstallerSpec.h"

#include <atomic>
#include <string>

namespace updraft::agent
{

// A copy of what the thread that installs a package needs: it shares nothing with the agent but the two flags.
struct InstallWork
{
    int id;
    std::string pkg;
    std::string sha;
    std::string from;
    std::string instDir;
    std::string dbFile;
    std::string stateDir;
    std::string mode;
    AgentConfig cfg;
    std::atomic<bool>* cancel;
    std::atomic<bool>* pause;
};

} // namespace updraft::agent
