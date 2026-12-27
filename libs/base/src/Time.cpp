#include "updraft/base/Time.h"

#include "updraft/base/Text.h"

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

std::optional<TimePoint> Time::parseIso(std::string_view s)
{
    int y;
    int mo;
    int d;
    int h;
    int mi;
    int sec;

    if (s.size() < 20 || s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':')
    {
        return std::nullopt;
    }

    if (!Text::fixedDigits(s, 0, 4, &y) || !Text::fixedDigits(s, 5, 2, &mo) || !Text::fixedDigits(s, 8, 2, &d) ||
        !Text::fixedDigits(s, 11, 2, &h) || !Text::fixedDigits(s, 14, 2, &mi) || !Text::fixedDigits(s, 17, 2, &sec))
    {
        return std::nullopt;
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

    std::size_t i = 19;
    int ms = 0;

    if (s[i] == '.')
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

        int frac = 0;
        Text::fixedDigits(s, start, std::min<std::size_t>(3, i - start), &frac);

        for (std::size_t k = i - start; k < 3; ++k)
        {
            frac *= 10;
        }

        ms = frac;
    }

    minutes offset{ 0 };

    if (i < s.size() && s[i] == 'Z' && i + 1 == s.size())
    {
    }
    else if (i + 6 == s.size() && (s[i] == '+' || s[i] == '-') && s[i + 3] == ':')
    {
        int oh;
        int om;

        if (!Text::fixedDigits(s, i + 1, 2, &oh) || !Text::fixedDigits(s, i + 4, 2, &om) || oh > 23 || om > 59)
        {
            return std::nullopt;
        }

        offset = hours(oh) + minutes(om);

        if (s[i] == '-')
        {
            offset = -offset;
        }
    }
    else
    {
        return std::nullopt;
    }

    return TimePoint(sys_days(ymd)) + hours(h) + minutes(mi) + seconds(sec) + milliseconds(ms) - offset;
}

} // namespace updraft::base
