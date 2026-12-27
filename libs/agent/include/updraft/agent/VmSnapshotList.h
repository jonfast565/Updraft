// +--------------------------------------------------------------------------------------------------+
// | File:        VmSnapshotList.h                                                                    |
// | Description: The snapshots of a VM as the hypervisor listed them after the agent's last look.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/VmSnapshot.h"
#include "updraft/base/Json.h"

#include <optional>
#include <vector>

namespace updraft::agent
{

// The snapshots of a VM as the hypervisor listed them after the agent's last look.
struct UPDRAFT_AGENT_EXPORT VmSnapshotList
{
    int total = 0;                 // all of them, also those someone made by hand
    std::vector<VmSnapshot> taken; // the ones this agent took, oldest first
    static base::Json toJson(const VmSnapshotList& l);
    static std::optional<VmSnapshotList> fromJson(const base::Json& o); // nullopt = not known
};

} // namespace updraft::agent
