#include "updraft/machine_care/StoredValues.h"

#include "updraft/base/LocalDateTime.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"

#include <algorithm>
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

bool StoredValues::readSeconds(std::string_view text, std::size_t* at, int* second, int* ms)
{
    std::size_t& i = *at;

    if (i >= text.size() || text[i] != ':')
    {
        return true;
    }

    if (!Text::fixedDigits(text, i + 1, 2, second))
    {
        return false;
    }

    i += 3;

    if (i >= text.size() || (text[i] != '.' && text[i] != ','))
    {
        return true;
    }

    const std::size_t start = ++i;

    while (i < text.size() && text[i] >= '0' && text[i] <= '9')
    {
        ++i;
    }

    if (i == start)
    {
        return false;
    }

    Text::fixedDigits(text, start, std::min<std::size_t>(3, i - start), ms);

    for (std::size_t digits = i - start; digits < 3; ++digits)
    {
        *ms *= 10;
    }

    return true;
}

std::optional<base::TimePoint> StoredValues::time(std::string_view text)
{
    int yearNumber;
    int monthNumber;
    int dayNumber;
    int hour;
    int minute;
    int second = 0;
    int ms = 0;

    if (text.size() < 16 || text[4] != '-' || text[7] != '-' || (text[10] != 'T' && text[10] != ' ') || text[13] != ':')
    {
        return std::nullopt;
    }

    if (!Text::fixedDigits(text, 0, 4, &yearNumber) || !Text::fixedDigits(text, 5, 2, &monthNumber) ||
        !Text::fixedDigits(text, 8, 2, &dayNumber) || !Text::fixedDigits(text, 11, 2, &hour) ||
        !Text::fixedDigits(text, 14, 2, &minute))
    {
        return std::nullopt;
    }

    std::size_t zone = 16;

    if (!readSeconds(text, &zone, &second, &ms) || hour > 23 || minute > 59 || second > 59)
    {
        return std::nullopt;
    }

    const year_month_day date{ year(yearNumber), month(unsigned(monthNumber)), day(unsigned(dayNumber)) };

    if (!date.ok())
    {
        return std::nullopt;
    }

    bool local = false;
    const auto off = offset(text.substr(zone), &local);

    if (!off)
    {
        return std::nullopt;
    }

    if (local)
    {
        return base::LocalTime::toUtc({ yearNumber, monthNumber, dayNumber, hour, minute, second }) + milliseconds(ms);
    }

    return base::TimePoint(sys_days(date)) + hours(hour) + minutes(minute) + seconds(second) + milliseconds(ms) - *off;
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
