#pragma once
#include "updraft/model/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"

#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace updraft {

// "Only run automatic updates between 02:00 and 05:00 on weekdays", in the machine's local time. Windows may cross
// midnight (22:00-04:00): the *start* day decides whether the window applies, so "sat 22:00-04:00" covers Saturday
// night into Sunday morning.
struct UPDRAFT_MODEL_EXPORT MaintenanceWindow {
    bool enabled = false;
    int startMinute = 0, endMinute = 0;   // minutes after local midnight
    std::set<int> days;                   // 1 = Monday .. 7 = Sunday; empty = every day

    bool contains(base::TimePoint t) const;
    // The first moment at or after `from` that is inside the window (`from` itself when it is already inside).
    base::TimePoint nextStart(base::TimePoint from) const;
    // {"start":"02:00","end":"05:00","days":["mon","tue"]}; start == end means "always"; {} = no window
    static std::optional<MaintenanceWindow> fromJson(const base::Json &o, std::string *error);
};

// When installing is allowed. Used the same way by a policy (the publisher: "not before Saturday 02:00", per host
// group) and by an agent config (the admin: "Sundays at 03:00"), so a fleet console and a local admin speak one language.
//   {"install_at": "2026-12-20T02:00:00Z"}            not before this moment; with a UTC offset it is absolute,
//                                                     without one it is the machine's local time
//   {"days": ["sat","sun"], "at": "03:00", "duration_minutes": 120}   a weekly slot (days optional = every day)
// Both may be given: both must hold.
struct UPDRAFT_MODEL_EXPORT InstallSchedule {
    std::optional<base::TimePoint> notBefore;
    MaintenanceWindow slot;                // enabled = a weekly slot

    bool empty() const { return !notBefore && !slot.enabled; }
    bool allows(base::TimePoint now) const;
    // `now` when installing is allowed, else the next moment it will be.
    base::TimePoint nextAllowed(base::TimePoint now) const;
    static std::optional<InstallSchedule> fromJson(const base::Json &o, std::string *error);
    // ISO 8601; no offset = local time (see base::LocalTime::parse)
    static std::optional<base::TimePoint> parseTime(std::string_view text);
};

} // namespace updraft
