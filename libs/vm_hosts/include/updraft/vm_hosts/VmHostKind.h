// +--------------------------------------------------------------------------------------------------+
// | File:        VmHostKind.h                                                                        |
// | Description: One line of VmHosts: a hypervisor's name in settings and commands, how to reach it, |
// |              and what a network is called there.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmSettings.h"

#include <functional>
#include <memory>
#include <string_view>

namespace updraft::vm_hosts
{

// One line of VmHosts: a hypervisor's name in settings and commands, how to reach it, and what a network is called
// there.
struct UPDRAFT_VM_HOSTS_EXPORT VmHostKind
{
    using Leave = std::function<bool()>; // once true, a tool still running is left to finish (the agent is quitting)

    const char* name;
    std::shared_ptr<VmHost> (*real)(const VmSettings& settings, const Leave& leave); // through its own tools
    bool (*validNetwork)(std::string_view network);
    const char* networks; // the same in words, after "must be"
};

} // namespace updraft::vm_hosts
