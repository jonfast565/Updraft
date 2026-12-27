// +--------------------------------------------------------------------------------------------------+
// | File:        MaintenanceWindow.h                                                                 |
// | Description: "Only run automatic updates between 02:00 and 05:00 on weekdays", in the machine's  |
// |              local time.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"

#include <optional>
#include <set>
#include <string>

namespace updraft
{

// "Only run automatic updates between 02:00 and 05:00 on weekdays", in the machine's local time. Windows may cross
// midnight (22:00-04:00): the *start* day decides whether the window applies, so "sat 22:00-04:00" covers Saturday
// night into Sunday morning.
struct UPDRAFT_MODEL_EXPORT MaintenanceWindow
{
    bool enabled = false;
    // minutes after local midnight
    int startMinute = 0;
    int endMinute = 0;
    std::set<int> days; // 1 = Monday .. 7 = Sunday; empty = every day

    bool contains(base::TimePoint t) const;
    // The first moment at or after `from` that is inside the window (`from` itself when it is already inside).
    base::TimePoint nextStart(base::TimePoint from) const;
    // {"start":"02:00","end":"05:00","days":["mon","tue"]}; start == end means "always"; {} = no window
    static std::optional<MaintenanceWindow> fromJson(const base::Json& o, std::string* error);

private:
    base::TimePoint firstMinute(base::TimePoint candidate, base::TimePoint from) const; // of the window, after `from`
};

} // namespace updraft
