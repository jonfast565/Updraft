// +--------------------------------------------------------------------------------------------------+
// | File:        VmSnapshot.h                                                                        |
// | Description: One snapshot of a virtual machine that the agent took: name, time, size and whether |
// |              memory is in it.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/Export.h"

#include <cstdint>
#include <string>

namespace updraft::vm_hosts
{

struct UPDRAFT_VM_HOSTS_EXPORT VmSnapshot
{
    enum class Memory
    {
        Unknown,
        Without,
        With
    };
    std::string name;
    std::string time;                // when this agent took it, ISO 8601 UTC
    std::int64_t bytes = -1;         // what it added to the VM's files when taken, -1 = not known; its disk grows later
    Memory memory = Memory::Unknown; // whether the running guest's memory is in it
};

} // namespace updraft::vm_hosts
