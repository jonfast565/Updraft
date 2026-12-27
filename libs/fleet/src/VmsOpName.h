// +--------------------------------------------------------------------------------------------------+
// | File:        VmsOpName.h                                                                         |
// | Description: The word under which a virtual machine operation is written.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/VmEntry.h"

namespace updraft::fleet
{

struct VmsOpName
{
    VmEntry::Op op;
    const char* name;
};

} // namespace updraft::fleet
