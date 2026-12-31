// +--------------------------------------------------------------------------------------------------+
// | File:        VmOther.h                                                                           |
// | Description: A VM its hypervisor knows, whoever made it.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmPower.h"
#include "updraft/vm_hosts/VmSource.h"

#include <string>

namespace updraft::vm_hosts
{

// A VM its hypervisor knows, whoever made it.
struct UPDRAFT_VM_HOSTS_EXPORT VmOther
{
    std::string name;
    // what create() copies it by: one of the two
    std::string templateRef;
    std::string sourceId;
    VmPower power; // Unknown = power() has to be asked, with that reference
    VmSource size = {};
};

} // namespace updraft::vm_hosts
