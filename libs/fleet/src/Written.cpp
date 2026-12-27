#include "Written.h"

#include "updraft/base/LocalDateTime.h"
#include "updraft/base/Time.h"

#include <cstdio>

namespace updraft::fleet
{

std::optional<int> Written::minuteOf(std::string_view s)
{
    if (s.size() != 5 || s[2] != ':')
    {
        return std::nullopt;
    }

    const int h = two(s, 0);
    const int m = two(s, 3);
    return h < 0 || h > 23 || m < 0 || m > 59 ? std::nullopt : std::optional(h * 60 + m);
}

std::optional<base::LocalDateTime> Written::date(std::string_view s)
{
    if (s.size() != 16)
    {
        return std::nullopt;
    }

    const auto t = base::Time::parseIso(std::string(s) + ":00Z"); // for impossible dates
    if (!t || base::Time::toIso(*t).substr(0, 16) != s)
    {
        return std::nullopt;
    }

    return base::LocalDateTime{ two(s, 0) * 100 + two(s, 2), two(s, 5), two(s, 8), two(s, 11), two(s, 14), 0 };
}

} // namespace updraft::fleet
