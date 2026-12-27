// +--------------------------------------------------------------------------------------------------+
// | File:        Removed.h                                                                           |
// | Description: Why the fleet server no longer has something it once stored: it reached the age the |
// |              owner set, or it made room under the cap on stored output.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <optional>
#include <string>

namespace updraft::fleet
{

// Why the fleet server no longer has something it once stored: it reached the age the owner set, or it made room under
// the cap on stored output. Answers carry it as "removed": {"at", "reason": "age", "days"} or {"at", "reason": "cap",
// "cap_bytes"}, with "unfinished" (and "answered": false) for work that never reported its end, so "removed" is never
// mistaken for "empty".
struct UPDRAFT_FLEET_EXPORT Removed
{
    enum class Reason
    {
        Age,
        Cap
    };
    std::string at; // UTC, ISO 8601
    Reason reason = Reason::Age;
    std::int64_t limit = 0; // days, or bytes for Cap
    std::int64_t unfinished =
        0; // machines that never said how it ended: those that started, and those named that never answered
    bool answered = true; // false: a command no machine ever answered

    base::Json toJson() const;
    static std::optional<Removed> fromJson(const base::Json& j); // nullopt for anything but the two forms above
    std::string text()
        // "removed after 30 days", "removed to keep stored output under 2.00 GiB"; "...; 2 machines never finished"
        const;

    static std::string days(std::int64_t n); // "1 day", "30 days"
};

} // namespace updraft::fleet
