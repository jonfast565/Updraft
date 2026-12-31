// +--------------------------------------------------------------------------------------------------+
// | File:        VmPower.h                                                                           |
// | Description: What a VM is doing now, as its hypervisor says.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/Export.h"

namespace updraft::vm_hosts
{

// What a VM is doing now, as its hypervisor says. Unknown is an answer too: nothing that could lose data is done on it.
enum class VmPower
{
    Unknown,
    Stopped,
    Suspended,
    Running
};

} // namespace updraft::vm_hosts
