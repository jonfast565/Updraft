// +--------------------------------------------------------------------------------------------------+
// | File:        VmEntry.h                                                                           |
// | Description: One thing to do with one virtual machine: create, start, stop, delete, snapshot and |
// |              the like.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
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
        Stop,     // the power goes off, whatever it was doing
        Shutdown, // the system in it is asked to shut down
        Reset,    // as its reset button: for one that hangs
        Suspend,
        Resume,
        Delete,
        Snapshot,
        Revert,
        DeleteSnapshot,
        Adopt,     // a VM the host has already, by the name its hypervisor shows; it is permanent from then on
        Keep,      // one of the agent's own is permanent: nothing deletes it
        Release,   // no longer: an adopted one is left to its owner, one of the agent's own may be deleted again
        PausePool, // the build pool `name` makes no more VMs; jobs that run go on
        ResumePool // it goes on, also one that stopped after failures
    };
    Op op = Op::Create;
    std::string name;       // the VM's label: lower case letters, digits and -, 1..40, starting with a letter
    std::string snapshot;   // snapshot, revert and delete-snapshot only: the snapshot's exact name
    std::string hypervisor; // create and adopt only: one of Vms::hypervisors()
    // create only, but for fromVm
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
