// +--------------------------------------------------------------------------------------------------+
// | File:        OwnedVm.h                                                                           |
// | Description: The agent's record of a virtual machine it created, and what it last did to it.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/Export.h"
#include "updraft/vm_hosts/VmSnapshotList.h"

#include <optional>
#include <string>

namespace updraft::agent
{

struct UPDRAFT_MACHINE_FACTS_EXPORT OwnedVm
{
    std::string name;
    std::string hypervisor;
    std::string id;
    // What this agent last did to it and the hypervisor confirmed: created | started | stopped | suspended | resumed |
    // reverted. Not the VM's state: someone may have used the hypervisor since. "" = not known (a record from before).
    std::string lastOp;
    std::optional<vm_hosts::VmSnapshotList> snapshots =
        std::nullopt;      // as the hypervisor last listed them; nullopt = not known
    bool bootDisk = false; // it was made with an iPXE boot disk or a seed disk
    bool seeded =
        false; // cloud-init set it up, which ties its network settings to its MAC: a copy needs a seed disk of its own
    bool permanent = false; // never deleted
    bool adopted = false;   // somebody else made it
};

} // namespace updraft::agent
