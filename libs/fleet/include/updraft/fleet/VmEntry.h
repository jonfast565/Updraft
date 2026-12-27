// +--------------------------------------------------------------------------------------------------+
// | File:        VmEntry.h                                                                           |
// | Description: One thing to do with one virtual machine: create, start, stop, delete, snapshot and |
// |              the like.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/VmSpec.h"

#include <optional>
#include <string>

namespace updraft::fleet
{

struct UPDRAFT_FLEET_EXPORT VmEntry
{
    enum class Op
    {
        Create,
        Start,
        Stop,
        Suspend,
        Resume,
        Delete,
        Snapshot,
        Revert,
        DeleteSnapshot
    };
    Op op = Op::Create;
    std::string name;     // the VM's label: lower case letters, digits and -, 1..40, starting with a letter
    std::string snapshot; // snapshot, revert and delete-snapshot only: the snapshot's exact name
    // create only
    std::string hypervisor; // one of Vms::hypervisors()
    // Exactly one source: an owner-listed VM to clone, a VM this agent made to copy, or what to make from nothing.
    std::string templateName;
    std::string copyOf;
    std::optional<VmSpec> spec;
    std::string mac;                // lower case; Fusion: 00:50:56:00:00:00-00:50:56:3f:ff:ff, the others: any unicast
    std::string network;            // an owner-named network
    std::string boot = "ipxe-disk"; // ipxe-disk (an iPXE boot disk chaining to this agent's boot server) | disk
    bool start = true;
    std::string image;  // with a spec: its disk starts as this image the owner listed, not empty
    std::string fromVm; // any VM on the host, by the name its hypervisor shows, where the owner allows that
};

} // namespace updraft::fleet
