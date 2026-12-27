// +--------------------------------------------------------------------------------------------------+
// | File:        LocalTime.h                                                                         |
// | Description: Conversions between UTC instants and the machine's local wall time, on the C        |
// |              library (<ctime>), so they follow the zone the OS is configured with (TZ on POSIX). |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"
#include "updraft/base/LocalDateTime.h"
#include "updraft/base/Time.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

// Conversions between UTC instants and the machine's local wall time, on the C library (<ctime>), so they follow the
// zone the OS is configured with (TZ on POSIX). On Windows the C++ zone database instead, following TZ when it names
// an IANA zone, else Windows' own zone. Daylight-saving edges resolve like Qt's: a wall time inside a gap
// moves forward past it, a repeated wall time means its first occurrence.
class UPDRAFT_BASE_EXPORT LocalTime
{
public:
    static LocalDateTime fromUtc(TimePoint t);
    static TimePoint toUtc(const LocalDateTime& local);
    // Whether this wall time exists as written (false inside a spring-forward gap).
    static bool exists(const LocalDateTime& local);
    // The date `days` after this one (wall clock: time of day unchanged).
    static LocalDateTime addDays(const LocalDateTime& local, int days);
    // ISO 8601: "2026-12-20T02:00[:00]" (local), with "Z" or "+01:00" (absolute); a space may replace the T.
    static std::optional<TimePoint> parse(std::string_view text);
    static std::string text(TimePoint t); // "2026-12-20 02:00", for people

private:
    static std::string_view withoutBlanks(std::string_view text);
    static bool readToMinutes(std::string_view text, LocalDateTime* time);
    // ":SS" and a fraction from `*at` on, which moves past them; true also when there are none.
    static bool readSeconds(std::string_view text, std::size_t* at, int* second);
};

} // namespace updraft::base
