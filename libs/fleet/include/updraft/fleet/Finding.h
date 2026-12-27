// +--------------------------------------------------------------------------------------------------+
// | File:        Finding.h                                                                           |
// | Description: What checking one compliance rule on a machine found, with the evidence.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Verdict.h"

#include <string>

namespace updraft::fleet
{

struct UPDRAFT_FLEET_EXPORT Finding
{
    std::string ruleId;
    Verdict verdict = Verdict::Unknown;
    std::string evidence; // "agent.version = 1.2.0 (needs >= 1.4.0)"
};

} // namespace updraft::fleet
