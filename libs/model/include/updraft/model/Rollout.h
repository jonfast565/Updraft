// +--------------------------------------------------------------------------------------------------+
// | File:        Rollout.h                                                                           |
// | Description: Puts a machine into a fixed bucket from 0 to 99 for a staged rollout of a version.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

#include <string_view>

namespace updraft
{

class UPDRAFT_MODEL_EXPORT Rollout
{
public:
    // Deterministic staged-rollout bucket in [0, 99] for a machine/product/version. SHA-256 (not a per-process
    // seeded hash), so a machine stays in the same bucket across restarts and across OSes.
    static int bucket(std::string_view machineId, std::string_view product, std::string_view version);
};

} // namespace updraft
