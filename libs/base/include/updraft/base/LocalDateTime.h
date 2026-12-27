// +--------------------------------------------------------------------------------------------------+
// | File:        LocalDateTime.h                                                                     |
// | Description: A wall-clock date and time in the machine's own time zone (what "Sundays at 03:00"  |
// |              means).                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

namespace updraft::base
{

// A wall-clock date and time in the machine's own time zone (what "Sundays at 03:00" means).
struct UPDRAFT_BASE_EXPORT LocalDateTime
{
    int year = 1970;
    int month = 1;
    int day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int weekday() const; // 1 = Monday .. 7 = Sunday

    int minuteOfDay() const { return hour * 60 + minute; }

    friend bool operator==(const LocalDateTime&, const LocalDateTime&) = default;
};

} // namespace updraft::base
