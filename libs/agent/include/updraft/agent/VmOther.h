// +--------------------------------------------------------------------------------------------------+
// | File:        VmOther.h                                                                           |
// | Description: A VM its hypervisor knows, whoever made it.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/VmPower.h"
#include "updraft/agent/VmSource.h"

#include <string>

namespace updraft::agent
{

// A VM its hypervisor knows, whoever made it.
struct UPDRAFT_AGENT_EXPORT VmOther
{
    std::string name;
    // what create() copies it by: one of the two
    std::string templateRef;
    std::string sourceId;
    VmPower power; // Unknown = power() has to be asked, with that reference
    VmSource size = {};
};

} // namespace updraft::agent
