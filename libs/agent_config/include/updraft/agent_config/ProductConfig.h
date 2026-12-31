// +--------------------------------------------------------------------------------------------------+
// | File:        ProductConfig.h                                                                     |
// | Description: One product the agent keeps up to date: its releases, channel, health check and     |
// |              install timing.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"
#include "updraft/agent_config/ProxySpec.h"
#include "updraft/github/RepoRef.h"

#include <string>
#include <vector>

namespace updraft::agent
{

struct UPDRAFT_AGENT_CONFIG_EXPORT ProductConfig
{
    std::string name;
    RepoRef repo; // GitHub repository holding the releases
    std::string channel = "stable";
    std::string installDir;      // overrides the script's InstallDir when set
    std::string tagPrefix = "v"; // release tag = tagPrefix + version
    std::vector<std::string>
        healthCheck; // program + args run after an install; non-zero exit triggers an automatic rollback
    int healthCheckTimeoutMs = 60000;
    // The updater's own package. The agent does not install it itself: it hands the verified package to `updraft-swap`
    // and exits. The helper installs it (journaled, not committed), restarts the agent, and commits once the new agent
    // has stayed up for `selfConfirmMs`; with no confirmation within `selfSwapTimeoutMs` it rolls everything back.
    // auto: install as soon as the policy says (default); ask: download and verify, then wait for the user to approve
    // (the tray shows what is new); download-only: the same without notifying anyone. "" = the agent's install_mode.
    std::string installMode;
    // When this product may be installed (overrides the agent's install_schedule): the admin's own slot.
    InstallSchedule installSchedule;
    bool self = false;
    // A package product: an OS package (os_packages) the signed policy's "packages" section versions, in place of a
    // repository's releases. Only name, channel, health_check and install_schedule apply to it. The catalogue has to
    // grant it.
    std::string package;
    int selfConfirmMs = 30000;
    int selfSwapTimeoutMs = 180000;
};

} // namespace updraft::agent
