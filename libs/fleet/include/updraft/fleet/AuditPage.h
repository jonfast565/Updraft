// +--------------------------------------------------------------------------------------------------+
// | File:        AuditPage.h                                                                         |
// | Description: The answer: entries oldest first.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::fleet
{

// The answer: entries oldest first. Read whole or refused whole.
struct UPDRAFT_FLEET_EXPORT AuditPage
{
    std::vector<AuditEntry> entries;
    std::int64_t next = 0;  // pass as `after` for what comes next
    std::int64_t first = 0; // the oldest entry the server still has; 0 when it has none
    bool more = false;
    int keptDays = 0; // 0 = the server keeps its record forever

    base::Json toJson() const;
    static std::optional<AuditPage> fromJson(const base::Json& j, std::string* why = nullptr);
};

} // namespace updraft::fleet
