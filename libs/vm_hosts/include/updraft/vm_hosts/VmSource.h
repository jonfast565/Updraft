// +--------------------------------------------------------------------------------------------------+
// | File:        VmSource.h                                                                          |
// | Description: What copying a VM takes; -1 = the hypervisor does not say.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/Export.h"

#include <cstdint>

namespace updraft::vm_hosts
{

// What copying a VM takes; -1 = the hypervisor does not say.
struct UPDRAFT_VM_HOSTS_EXPORT VmSource
{
    std::int64_t diskBytes = -1; // its largest disk as the guest sees it
    std::int64_t copyBytes = -1; // what its files take now
    std::int64_t freeBytes = -1; // where the copy goes
};

} // namespace updraft::vm_hosts
