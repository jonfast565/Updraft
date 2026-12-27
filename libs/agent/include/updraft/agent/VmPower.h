// +--------------------------------------------------------------------------------------------------+
// | File:        VmPower.h                                                                           |
// | Description: What a VM is doing now, as its hypervisor says.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"

namespace updraft::agent
{

// What a VM is doing now, as its hypervisor says. Unknown is an answer too: nothing that could lose data is done on it.
enum class VmPower
{
    Unknown,
    Stopped,
    Suspended,
    Running
};

} // namespace updraft::agent
