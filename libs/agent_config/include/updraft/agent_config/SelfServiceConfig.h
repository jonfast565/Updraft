// +--------------------------------------------------------------------------------------------------+
// | File:        SelfServiceConfig.h                                                                 |
// | Description: What whoever sits at this machine may see and do there without being its            |
// |              administrator (SelfService).                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace updraft::agent
{

// What whoever sits at this machine may see and do there without being its administrator (SelfService).
struct UPDRAFT_AGENT_CONFIG_EXPORT SelfServiceConfig
{
    bool health =
        true; // its disks, memory and load, and which of the fleet's rules it fails; nothing of it is sent anywhere
    bool programs = true;              // their own ones; their window does it, with their own rights
    std::vector<std::string> services; // may be restarted; none unless an administrator lists them
    static constexpr std::size_t kMostServices = 32;
    bool help =
        // ask whoever looks after this computer: the note goes to the fleet server, which shows it to people there
        false;
    // Who may become an administrator of this computer without asking anybody, and for how many minutes at most.
    // Works only with accounts.enabled, and only for accounts of this computer.
    std::map<std::string, int> admin;
    static constexpr std::size_t kMostAdmins = 32;

    bool any() const { return health || programs || help || !services.empty() || !admin.empty(); }
};

} // namespace updraft::agent
