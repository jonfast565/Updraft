// +--------------------------------------------------------------------------------------------------+
// | File:        VmSnapshotList.h                                                                    |
// | Description: The snapshots of a VM as the hypervisor listed them after the agent's last look.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmSnapshot.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::vm_hosts
{

// The snapshots of a VM as the hypervisor listed them after the agent's last look.
struct UPDRAFT_VM_HOSTS_EXPORT VmSnapshotList
{
    int total = 0;                 // all of them, also those someone made by hand
    std::vector<VmSnapshot> taken; // the ones this agent took, oldest first
    static base::Json toJson(const VmSnapshotList& list);
    static std::optional<VmSnapshotList> fromJson(const base::Json& json); // nullopt = not known

private:
    static std::string memoryName(VmSnapshot::Memory memory); // "" = unknown
    static VmSnapshot::Memory memoryOf(const std::string& name);
};

} // namespace updraft::vm_hosts
