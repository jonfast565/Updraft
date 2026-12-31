#include "updraft/base/Time.h"

#include "updraft/base/LocalDateTime.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdio>

namespace updraft::base
{

using namespace std::chrono;

TimePoint Time::now()
{
    return time_point_cast<milliseconds>(system_clock::now());
}

std::string Time::toIso(TimePoint t, bool withMillis)
{
    const auto day = floor<days>(t);
    const year_month_day ymd{ day };
    const hh_mm_ss hms{ t - day };
    char buf[40];

    std::snprintf(buf, sizeof buf, "%04d-%02u-%02uT%02d:%02d:%02d", int(ymd.year()), unsigned(ymd.month()),
                  unsigned(ymd.day()), int(hms.hours().count()), int(hms.minutes().count()),
                  int(hms.seconds().count()));

    std::string text = buf;

    if (withMillis)
    {
        std::snprintf(buf, sizeof buf, ".%03d", int(hms.subseconds().count()));
        text += buf;
    }

    return text + 'Z';
}

std::optional<TimePoint> Time::parseOwn(std::string_view text)
{
    const auto time = parseIso(text);

    return time && toIso(*time) == text ? time : std::nullopt;
}

std::optional<TimePoint> Time::parseIso(std::string_view s)
{
    LocalDateTime written; // as in the text, whatever its offset

    if (s.size() < 20 || s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':')
    {
        return std::nullopt;
    }

    if (!Text::fixedDigits(s, 0, 4, &written.year) || !Text::fixedDigits(s, 5, 2, &written.month) ||
        !Text::fixedDigits(s, 8, 2, &written.day) || !Text::fixedDigits(s, 11, 2, &written.hour) ||
        !Text::fixedDigits(s, 14, 2, &written.minute) || !Text::fixedDigits(s, 17, 2, &written.second))
    {
        return std::nullopt;
    }

    if (written.hour > 23 || written.minute > 59 || written.second > 59)
    {
        return std::nullopt;
    }

    const year_month_day ymd{ year(written.year), month(unsigned(written.month)), day(unsigned(written.day)) };

    if (!ymd.ok())
    {
        return std::nullopt;
    }

    std::size_t at = 19;
    int millis = 0;

    if (!readFraction(s, &at, &millis))
    {
        return std::nullopt;
    }

    const auto offset = readOffset(s.substr(at));

    if (!offset)
    {
        return std::nullopt;
    }

    return TimePoint(sys_days(ymd)) + hours(written.hour) + minutes(written.minute) + seconds(written.second) +
           milliseconds(millis) - *offset;
}

bool Time::readFraction(std::string_view s, std::size_t* at, int* millis)
{
    if (s[*at] != '.')
    {
        return true;
    }

    const std::size_t start = ++*at;

    while (*at < s.size() && s[*at] >= '0' && s[*at] <= '9')
    {
        ++*at;
    }

    if (*at == start)
    {
        return false;
    }

    Text::fixedDigits(s, start, std::min<std::size_t>(3, *at - start), millis);

    for (std::size_t k = *at - start; k < 3; ++k)
    {
        *millis *= 10;
    }

    return true;
}

std::optional<minutes> Time::readOffset(std::string_view zone)
{
    if (zone == "Z")
    {
        return minutes(0);
    }

    if (zone.size() != 6 || (zone[0] != '+' && zone[0] != '-') || zone[3] != ':')
    {
        return std::nullopt;
    }

    int hour;
    int minute;

    if (!Text::fixedDigits(zone, 1, 2, &hour) || !Text::fixedDigits(zone, 4, 2, &minute) || hour > 23 || minute > 59)
    {
        return std::nullopt;
    }

    const minutes offset = hours(hour) + minutes(minute);

    return zone[0] == '-' ? -offset : offset;
}

} // namespace updraft::base
