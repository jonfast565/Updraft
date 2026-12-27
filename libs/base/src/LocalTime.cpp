#include "updraft/base/LocalTime.h"

#include "CTime.h"
#include "updraft/base/LocalDateTime.h"
#include "updraft/base/Text.h"
#include "Zone.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

#if defined(_WIN32) && !defined(UPDRAFT_WIN9X)
// UPDRAFT_WIN9X: Windows 95 and 98 (apps/updraft9x) have no zone database, so they stay with the C library alone.
#endif
namespace updraft::base
{

using namespace std::chrono;

LocalDateTime LocalTime::fromUtc(TimePoint t)
{
#ifdef UPDRAFT_ZONE_DATABASE
    if (const time_zone* z = Zone::get())
    {
        return Zone::from(z->to_local(floor<seconds>(t)));
    }
#endif

    return CTime::fromTm(CTime::local(system_clock::to_time_t(t)));
}

bool LocalTime::exists(const LocalDateTime& l)
{
#ifdef UPDRAFT_ZONE_DATABASE
    if (const time_zone* z = Zone::get())
    {
        return z->get_info(Zone::of(l)).result != local_info::nonexistent;
    }
#endif

    return CTime::exact(l, 0) || CTime::exact(l, 1);
}

TimePoint LocalTime::toUtc(const LocalDateTime& l)
{
#ifdef UPDRAFT_ZONE_DATABASE
    // first: the only offset, the first occurrence's in a repeated hour, the one before a gap (moving the time forward)
    if (const time_zone* z = Zone::get())
    {
        return time_point_cast<milliseconds>(
            sys_seconds{ (Zone::of(l) - z->get_info(Zone::of(l)).first.offset).time_since_epoch() });
    }
#endif

    const auto dst = CTime::exact(l, 1), std = CTime::exact(l, 0);
    std::time_t t;

    if (dst && std)
    {
        t = std::min(*dst, *std); // repeated hour: the first occurrence
    }
    else if (dst || std)
    {
        t = dst ? *dst : *std;
    }
    else
    {
        // gap: as written in the zone's offset before the change, i.e. moved forward
        std::tm tm = CTime::toTm(l, 0);
        t = std::mktime(&tm);
    }

    return time_point_cast<milliseconds>(system_clock::from_time_t(t));
}

LocalDateTime LocalTime::addDays(const LocalDateTime& l, int n)
{
    const sys_days d =
        sys_days{ year_month_day{ year(l.year), month(unsigned(l.month)), day(unsigned(l.day)) } } + days(n);
    const year_month_day ymd{ d };
    LocalDateTime r = l;
    r.year = int(ymd.year());
    r.month = int(unsigned(ymd.month()));
    r.day = int(unsigned(ymd.day()));
    return r;
}

std::optional<TimePoint> LocalTime::parse(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
    {
        text.remove_prefix(1);
    }

    while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
    {
        text.remove_suffix(1);
    }

    LocalDateTime l;

    if (text.size() < 16 || text[4] != '-' || text[7] != '-' || (text[10] != 'T' && text[10] != ' ') || text[13] != ':')
    {
        return std::nullopt;
    }

    if (!Text::fixedDigits(text, 0, 4, &l.year) || !Text::fixedDigits(text, 5, 2, &l.month) ||
        !Text::fixedDigits(text, 8, 2, &l.day) || !Text::fixedDigits(text, 11, 2, &l.hour) ||
        !Text::fixedDigits(text, 14, 2, &l.minute))
    {
        return std::nullopt;
    }

    std::size_t i = 16;

    if (i < text.size() && text[i] == ':')
    {
        if (!Text::fixedDigits(text, i + 1, 2, &l.second))
        {
            return std::nullopt;
        }

        i += 3;

        if (i < text.size() && text[i] == '.')
        {
            // fractions of a second: accepted, dropped
            const std::size_t start = ++i;

            while (i < text.size() && text[i] >= '0' && text[i] <= '9')
            {
                ++i;
            }

            if (i == start)
            {
                return std::nullopt;
            }
        }
    }

    if (l.hour > 23 || l.minute > 59 || l.second > 59 ||
        !year_month_day{ year(l.year), month(unsigned(l.month)), day(unsigned(l.day)) }.ok())
    {
        return std::nullopt;
    }

    const std::string_view zone = text.substr(i);

    if (zone.empty())
    {
        return toUtc(l);
    }

    // An absolute time: let Time do the offset (it wants seconds and an offset with a colon).
    std::string iso(text.substr(0, 10));
    char buf[16];
    std::snprintf(buf, sizeof buf, "T%02d:%02d:%02d", l.hour, l.minute, l.second);
    iso += buf;

    if (zone.size() == 5 && (zone[0] == '+' || zone[0] == '-'))
    {
        iso += std::string(zone.substr(0, 3)) + ':' + std::string(zone.substr(3));
    }
    else
    {
        iso += zone;
    }

    return Time::parseIso(iso);
}

std::string LocalTime::text(TimePoint t)
{
    const LocalDateTime l = fromUtc(t);
    char out[64];
    std::snprintf(out, sizeof out, "%04d-%02d-%02d %02d:%02d", l.year, l.month, l.day, l.hour, l.minute);
    return out;
}

} // namespace updraft::base
