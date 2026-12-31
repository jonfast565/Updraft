// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareContext.h                                                                   |
// | Description: What the software classes work with: parts of the agent, some of which come and go  |
// |              with it (hence the pointers).                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SoftwareHost.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/SoftwareIcons.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/agent_install/SelfUpdate.h"
#include "updraft/agent_work/PackageDesk.h"
#include "updraft/agent_work/PackageRunner.h"
#include "updraft/state/StateDb.h"

#include <functional>
#include <memory>

namespace updraft::agent
{

// What the software classes work with: parts of the agent, some of which come and go with it (hence the pointers).
struct SoftwareContext
{
    const AgentConfig& config;
    StateDb& db;
    Voice& voice;
    const std::unique_ptr<CentralSettings>& settings;
    const std::unique_ptr<Catalogue>& catalogue;
    const std::unique_ptr<Chosen>& chosen;
    const std::unique_ptr<SoftwareIcons>& icons;
    const std::unique_ptr<InstallDesk>& installs;
    const std::unique_ptr<ReleaseDesk>& releases;
    const std::unique_ptr<PackageDesk>& packages;
    const std::unique_ptr<PolicyDesk>& policy;
    const std::unique_ptr<SelfUpdate>& selfUpdate;
    SoftwareHost& host;
    std::function<void()> changed = {}; // tells windows and the fleet; the desk's

    // null while there is nothing for it to do
    PackageRunner* runner() const { return packages ? packages->runner() : nullptr; }
};

} // namespace updraft::agent
