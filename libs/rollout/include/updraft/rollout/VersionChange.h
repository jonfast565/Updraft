// +--------------------------------------------------------------------------------------------------+
// | File:        VersionChange.h                                                                     |
// | Description: A product version, rolled out through the signed policy.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rollout/Export.h"

#include <string>

namespace updraft::rollout
{

// A product version, rolled out through the signed policy.
struct UPDRAFT_ROLLOUT_EXPORT VersionChange
{
    std::string product;
    std::string version;
    std::string channel = "stable";
    std::string policyFile; // the local channels.json that each ring edits and signs
};

} // namespace updraft::rollout
