// +--------------------------------------------------------------------------------------------------+
// | File:        VmCreated.h                                                                         |
// | Description: What creating a virtual machine gave: its id and MAC address, or why it failed.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/Export.h"

#include <string>

namespace updraft::vm_hosts
{

struct UPDRAFT_VM_HOSTS_EXPORT VmCreated
{
    std::string id;   // what the agent keeps to find it again: the .vmx path, or UTM's VM id
    std::string mac;  // as the hypervisor reports it after creating
    std::string code; // "" | tool | automation | exists
    std::string error;
    bool unfinished = false; // the hypervisor may still be at it, so nothing it made is taken away
};

} // namespace updraft::vm_hosts
