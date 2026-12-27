// +--------------------------------------------------------------------------------------------------+
// | File:        RingTarget.h                                                                        |
// | Description: Who a ring adds: a share of the machines, or some host groups.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Export.h"

#include <string>
#include <vector>

namespace updraft::rollout
{

// Who a ring adds: a share of the machines, or some host groups. Rings are cumulative.
struct UPDRAFT_ROLLOUT_EXPORT RingTarget
{
    int percent = 0; // 1..100, or 0 when the ring names groups
    std::vector<std::string> groups;

    bool everyone() const { return percent == 100; }

    std::string text() const; // "5%", "Everyone", "Groups: lab, qa"
};

} // namespace updraft::rollout
