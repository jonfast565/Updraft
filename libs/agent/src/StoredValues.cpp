#include "updraft/agent/StoredValues.h"

#include "updraft/base/LocalDateTime.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"

#include <charconv>
#include <cstdio>

namespace updraft::agent
{

using namespace std::chrono;
using base::Text;

std::optional<minutes> StoredValues::offset(std::string_view z, bool* local)
{
    *local = z.empty();

    if (z.empty())
    {
        return minutes(0);
    }

    if (z == "Z" || z == "z")
    {
        return minutes(0);
    }

    if (z[0] != '+' && z[0] != '-')
    {
        return std::nullopt;
    }

    int h = 0;
    int m = 0;

    if (z.size() == 3 && Text::fixedDigits(z, 1, 2, &h))
    {
    }
    else if (z.size() == 5 && Text::fixedDigits(z, 1, 2, &h) && Text::fixedDigits(z, 3, 2, &m))
    {
    }
    else if (z.size() == 6 && z[3] == ':' && Text::fixedDigits(z, 1, 2, &h) && Text::fixedDigits(z, 4, 2, &m))
    {
    }
    else
    {
        return std::nullopt;
    }

    if (h > 23 || m > 59)
    {
        return std::nullopt;
    }

    const minutes off = hours(h) + minutes(m);
    return z[0] == '-' ? -off : off;
}

std::optional<base::TimePoint> StoredValues::time(std::string_view s)
{
    int y;
    int mo;
    int d;
    int h;
    int mi;
    int sec = 0;
    int ms = 0;

    if (s.size() < 16 || s[4] != '-' || s[7] != '-' || (s[10] != 'T' && s[10] != ' ') || s[13] != ':')
    {
        return std::nullopt;
    }

    if (!Text::fixedDigits(s, 0, 4, &y) || !Text::fixedDigits(s, 5, 2, &mo) || !Text::fixedDigits(s, 8, 2, &d) ||
        !Text::fixedDigits(s, 11, 2, &h) || !Text::fixedDigits(s, 14, 2, &mi))
    {
        return std::nullopt;
    }

    std::size_t i = 16;

    if (i < s.size() && s[i] == ':')
    {
        if (!Text::fixedDigits(s, i + 1, 2, &sec))
        {
            return std::nullopt;
        }

        i += 3;

        if (i < s.size() && (s[i] == '.' || s[i] == ','))
        {
            const std::size_t start = ++i;

            while (i < s.size() && s[i] >= '0' && s[i] <= '9')
            {
                ++i;
            }

            if (i == start)
            {
                return std::nullopt;
            }

            Text::fixedDigits(s, start, std::min<std::size_t>(3, i - start), &ms);

            for (std::size_t k = i - start; k < 3; ++k)
            {
                ms *= 10;
            }
        }
    }

    if (h > 23 || mi > 59 || sec > 59)
    {
        return std::nullopt;
    }

    const year_month_day ymd{ year(y), month(unsigned(mo)), day(unsigned(d)) };

    if (!ymd.ok())
    {
        return std::nullopt;
    }

    bool local = false;
    const auto off = offset(s.substr(i), &local);

    if (!off)
    {
        return std::nullopt;
    }

    if (local)
    {
        return base::LocalTime::toUtc({ y, mo, d, h, mi, sec }) + milliseconds(ms);
    }

    return base::TimePoint(sys_days(ymd)) + hours(h) + minutes(mi) + seconds(sec) + milliseconds(ms) - *off;
}

std::string StoredValues::localTimeText(base::TimePoint t)
{
    const base::LocalDateTime time = base::LocalTime::fromUtc(t);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02d", time.year, time.month, time.day, time.hour,
                  time.minute, time.second);
    return buf;
}

base::TimePoint StoredValues::addLocalYears(base::TimePoint t, int years)
{
    base::LocalDateTime time = base::LocalTime::fromUtc(t);
    time.year += years;

    // 29 February into a year without one: the last day of February, as Qt does
    if (time.month == 2 && time.day == 29 && !year(time.year).is_leap())
    {
        time.day = 28;
    }

    return base::LocalTime::toUtc(time) + (t - floor<seconds>(t));
}

std::optional<std::int64_t> StoredValues::serial(std::string_view s)
{
    if (s.empty())
    {
        return 0;
    }

    std::int64_t v = 0;

    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc() || end != s.data() + s.size() || v < 0)
    {
        return std::nullopt;
    }

    return v;
}

} // namespace updraft::agent
