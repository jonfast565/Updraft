// +--------------------------------------------------------------------------------------------------+
// | File:        Posture.h                                                                           |
// | Description: Fact key -> answer.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/machine_facts/Export.h"
#include "updraft/machine_facts/PostureFact.h"

#include <map>
#include <optional>
#include <string>

namespace updraft::agent
{

// Fact key -> answer. A fact that does not apply to this platform is not in it.
struct UPDRAFT_MACHINE_FACTS_EXPORT Posture
{
    std::map<std::string, PostureFact> facts;
    std::optional<base::TimePoint> bootedAt;

    // As reported: "security.firewall":"on", or "unknown" with "security.firewall.reason"; os.last_boot in seconds
    // before `now`.
    base::Json toJson(base::TimePoint now) const;
};

} // namespace updraft::agent
