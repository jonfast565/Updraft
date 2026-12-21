#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/base/Json.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet {

// One entry of the fleet server's record of admin actions. The server writes them; updraftctl and the console read them
// as untrusted text: the server is only a relay, so its record can be wrong.
struct UPDRAFT_FLEET_EXPORT AuditEntry {
    static constexpr std::size_t kMaxDetailBytes = 8 * 1024;
    std::int64_t id = 0;         // increasing; a gap is something the server removed or lost
    std::string ts;              // UTC, ISO 8601
    std::string event;           // command-pushed, rules-changed, output-read, sweep, ...
    std::string outcome;         // ok, refused or failed
    std::string subject;         // the command, or the install log, it is about; "" when neither
    base::Json detail = base::Json::Object{};

    base::Json toJson() const;
    static std::optional<AuditEntry> fromJson(const base::Json &j, std::string *why = nullptr);

    std::string title() const;     // "Command sent"; the event's own name when this build does not know it
    std::string details() const;   // "install acme 2.1.0 to 3 machines, serial 1766…, key 1f2e3d4c5b6a7988"

    static bool isPlain(std::string_view s);                          // no control characters
    static std::string clean(std::string_view s, std::size_t max);    // valid UTF-8, control characters as '?', cut to size
};

// ?after=N&limit=M of GET /admin/audit. Without `after`: the newest `limit` entries.
struct UPDRAFT_FLEET_EXPORT AuditQuery {
    static constexpr std::int64_t kDefaultLimit = 100;
    static constexpr std::int64_t kMaxLimit = 500;
    std::optional<std::int64_t> after;
    std::int64_t limit = kDefaultLimit;

    // "" = not given. Digits only; nullopt and *why for anything else, or a limit outside 1 to kMaxLimit.
    static std::optional<AuditQuery> parse(std::string_view after, std::string_view limit, std::string *why);
};

// The answer: entries oldest first. Read whole or refused whole.
struct UPDRAFT_FLEET_EXPORT AuditPage {
    std::vector<AuditEntry> entries;
    std::int64_t next = 0;       // pass as `after` for what comes next
    std::int64_t first = 0;      // the oldest entry the server still has; 0 when it has none
    bool more = false;
    int keptDays = 0;            // 0 = the server keeps its record forever

    base::Json toJson() const;
    static std::optional<AuditPage> fromJson(const base::Json &j, std::string *why = nullptr);
};

} // namespace updraft::fleet
