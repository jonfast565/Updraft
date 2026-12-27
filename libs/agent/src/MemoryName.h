// +--------------------------------------------------------------------------------------------------+
// | File:        MemoryName.h                                                                        |
// | Description: The word under which a VM snapshot's memory state is written.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/VmSnapshot.h"

namespace updraft::agent
{

struct MemoryName
{
    using Memory = VmSnapshot::Memory;

    Memory memory;
    const char* name;
};

} // namespace updraft::agent
