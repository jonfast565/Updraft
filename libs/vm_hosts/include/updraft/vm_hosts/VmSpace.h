// +--------------------------------------------------------------------------------------------------+
// | File:        VmSpace.h                                                                           |
// | Description: The space a VM's own files take, by name so what a snapshot added can be told.      |
// |              nullopt from the host = cannot tell.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/Export.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace updraft::vm_hosts
{

// The space a VM's own files take, by name so what a snapshot added can be told. nullopt from the host = cannot tell.
struct UPDRAFT_VM_HOSTS_EXPORT VmSpace
{
    std::map<std::string, std::int64_t> files; // every file of the VM -> bytes
    std::int64_t snapshotBytes = 0;            // those the hypervisor keeps for snapshots (deltas, saved states)
    std::int64_t largestDelta = 0;             // the biggest snapshot disk: merging one may need as much again
    std::int64_t memoryBytes = 0;              // the guest's memory, 0 = not known
    std::int64_t freeBytes = -1;               // on the volume that holds them, -1 = not known
    // For a host that keeps snapshots inside the disks: each one's saved memory, 0 = none was saved.
    std::optional<std::map<std::string, std::int64_t>> states = std::nullopt;
    bool measured = true; // false: the files are not the host's to see, so what a snapshot added is not known
    std::int64_t total() const;
};

} // namespace updraft::vm_hosts
