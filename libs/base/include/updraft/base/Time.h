// +--------------------------------------------------------------------------------------------------+
// | File:        Time.h                                                                              |
// | Description: UTC timestamps as ISO-8601 text, the form every Updraft document and database row   |
// |              uses.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

using TimePoint = std::chrono::sys_time<std::chrono::milliseconds>;

// UTC timestamps as ISO-8601 text, the form every Updraft document and database row uses.
class UPDRAFT_BASE_EXPORT Time
{
public:
    static TimePoint now();
    // "2026-12-18T09:30:00Z", or with milliseconds "2026-12-18T09:30:00.123Z".
    static std::string toIso(TimePoint t, bool withMillis = false);
    // Accepts YYYY-MM-DDTHH:MM:SS[.fff](Z|+HH:MM|-HH:MM); nullopt on anything else, including impossible dates.
    static std::optional<TimePoint> parseIso(std::string_view text);
    static std::optional<TimePoint> parseOwn(std::string_view text); // only as toIso() writes it

private:
    // ".fff" from `*at` on, which moves past it; true also when there is none.
    static bool readFraction(std::string_view s, std::size_t* at, int* millis);
    static std::optional<std::chrono::minutes> readOffset(std::string_view zone); // "Z", "+HH:MM" or "-HH:MM"
};

} // namespace updraft::base
