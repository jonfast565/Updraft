// +--------------------------------------------------------------------------------------------------+
// | File:        MemoryName.h                                                                        |
// | Description: The word under which a VM snapshot's memory state is written.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/VmSnapshot.h"

namespace updraft::vm_hosts
{

struct MemoryName
{
    using Memory = VmSnapshot::Memory;

    Memory memory;
    const char* name;
};

} // namespace updraft::vm_hosts
