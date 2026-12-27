// +--------------------------------------------------------------------------------------------------+
// | File:        AuditQuery.h                                                                        |
// | Description: ?after=N&limit=M of GET /admin/audit.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// ?after=N&limit=M of GET /admin/audit. Without `after`: the newest `limit` entries.
struct UPDRAFT_FLEET_EXPORT AuditQuery
{
    static constexpr std::int64_t kDefaultLimit = 100;
    static constexpr std::int64_t kMaxLimit = 500;
    std::optional<std::int64_t> after;
    std::int64_t limit = kDefaultLimit;

    // "" = not given. Digits only; nullopt and *why for anything else, or a limit outside 1 to kMaxLimit.
    static std::optional<AuditQuery> parse(std::string_view after, std::string_view limit, std::string* why);

    static std::optional<std::int64_t> digits(std::string_view s);
};

} // namespace updraft::fleet
