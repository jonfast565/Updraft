// +--------------------------------------------------------------------------------------------------+
// | File:        Clock.h                                                                             |
// | Description: Reads and writes times of day and day names, as in install schedules and            |
// |              maintenance windows.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <cctype>
#include <cmath>
#include <cstdio>

namespace updraft
{

class Clock
{
public:
    // "HH:mm" -> minutes after midnight
    static std::optional<int> parseHhMm(std::string_view s);

    static std::string hhMm(int minutes)
    {
        char b[8];

        std::snprintf(b, sizeof b, "%02d:%02d", minutes / 60, minutes % 60);
        return b;
    }

    // "mon".."sun" (only the first three letters count, any case) -> 1..7
    static int dayNumber(const std::string& name);

    // A number with an integral value, else `def`.
    static int intOr(const base::Json& v, int def);
};

} // namespace updraft
