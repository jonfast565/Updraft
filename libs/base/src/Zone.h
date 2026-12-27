// +--------------------------------------------------------------------------------------------------+
// | File:        Zone.h                                                                              |
// | Description: The Windows C library reads TZ as US-style rules only ("CET-1CEST" gets America's   |
// |              change dates), so Windows uses the C++ zone database: TZ when it names a zone       |
// |              ("Europe/Berlin"), else the zone Windows is set to.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/LocalDateTime.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

#if defined(_WIN32) && !defined(UPDRAFT_WIN9X)
// UPDRAFT_WIN9X: Windows 95 and 98 (apps/updraft9x) have no zone database, so they stay with the C library alone.
#define UPDRAFT_ZONE_DATABASE
#endif

namespace updraft::base
{

using namespace std::chrono;
#ifdef UPDRAFT_ZONE_DATABASE
// The Windows C library reads TZ as US-style rules only ("CET-1CEST" gets America's change dates), so Windows uses the
// C++ zone database: TZ when it names a zone ("Europe/Berlin"), else the zone Windows is set to. Null when the
// database cannot be read; the C library is used then.
class Zone
{
public:
    static const time_zone* get();

    static local_seconds of(const LocalDateTime& l)
    {
        return local_days{ year_month_day{ year(l.year), month(unsigned(l.month)), day(unsigned(l.day)) } } +
               hours(l.hour) + minutes(l.minute) + seconds(l.second);
    }

    static LocalDateTime from(local_seconds t);

private:
    static const time_zone* called(const std::string& name); // null when the database has none of that name
};

#endif

} // namespace updraft::base
