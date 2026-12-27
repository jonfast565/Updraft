// +--------------------------------------------------------------------------------------------------+
// | File:        InstallSchedule.h                                                                   |
// | Description: When installing is allowed.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"
#include "updraft/model/MaintenanceWindow.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

// When installing is allowed. Used the same way by a policy (the publisher: "not before Saturday 02:00", per host
// group) and by an agent config (the admin: "Sundays at 03:00"), so a fleet console and a local admin speak one
// language.
//   {"install_at": "2026-12-20T02:00:00Z"}            not before this moment; with a UTC offset it is absolute,
//                                                     without one it is the machine's local time
//   {"days": ["sat","sun"], "at": "03:00", "duration_minutes": 120}   a weekly slot (days optional = every day)
// Both may be given: both must hold.
struct UPDRAFT_MODEL_EXPORT InstallSchedule
{
    std::optional<base::TimePoint> notBefore;
    MaintenanceWindow slot; // enabled = a weekly slot

    bool empty() const { return !notBefore && !slot.enabled; }

    bool allows(base::TimePoint now) const;
    // `now` when installing is allowed, else the next moment it will be.
    base::TimePoint nextAllowed(base::TimePoint now) const;
    static std::optional<InstallSchedule> fromJson(const base::Json& o, std::string* error);
    // ISO 8601; no offset = local time (see base::LocalTime::parse)
    static std::optional<base::TimePoint> parseTime(std::string_view text);

private:
    static std::optional<MaintenanceWindow> slotFromJson(const base::Json& o, std::string* error);
};

} // namespace updraft
