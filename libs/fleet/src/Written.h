// +--------------------------------------------------------------------------------------------------+
// | File:        Written.h                                                                           |
// | Description: Reads and writes the times and dates of task schedules.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/LocalDateTime.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet
{

class Written
{
public:
    static std::string clock(int minute)
    {
        char b[16];

        std::snprintf(b, sizeof b, "%02d:%02d", minute / 60 % 24, minute % 60);
        return b;
    }

    static std::string day(const base::LocalDateTime& d)
    {
        char b[40];

        std::snprintf(b, sizeof b, "%04d-%02d-%02d", d.year, d.month, d.day);
        return b;
    }

    // Two digits at `at`, or -1.
    static int two(std::string_view s, std::size_t at)
    {
        const auto digit = [&](std::size_t i)
        {
            return i < s.size() && s[i] >= '0' && s[i] <= '9' ? s[i] - '0' : -100;
        };

        return std::max(-1, digit(at) * 10 + digit(at + 1));
    }

    static std::optional<int> minuteOf(std::string_view s);

    // "2026-12-31T03:00" and nothing longer: a moment with an offset would be another one on every machine's wall.
    static std::optional<base::LocalDateTime> date(std::string_view s);
};

} // namespace updraft::fleet
