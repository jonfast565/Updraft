// +--------------------------------------------------------------------------------------------------+
// | File:        SimpleOp.h                                                                          |
// | Description: Each op on a VM the agent made: the host call and what the output and the record    |
// |              say once it is done.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/VmHost.h"
#include "updraft/fleet/VmEntry.h"

namespace updraft::agent
{

// Each op on a VM the agent made: the host call and what the output and the record say once it is done.
struct SimpleOp
{
    using Op = fleet::VmEntry::Op;

    Op op;
    std::string (VmHost::*call)(const std::string&);
    const char* done;
};

} // namespace updraft::agent
