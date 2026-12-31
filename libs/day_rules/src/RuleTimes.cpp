#include "updraft/day_rules/RuleTimes.h"

#include "updraft/base/LocalDateTime.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdio>

namespace updraft::fleet
{

using base::LocalDateTime;
using base::LocalTime;
using base::TimePoint;
using namespace std::chrono;

RuleTimes RuleTimes::make(std::string_view rule, Day start, TimePoint issued, TimePoint until)
{
    RuleTimes times;
    times.m_text = base::Text::trimmed(rule);
    times.m_start = start;
    const Day approvedOn = floor<std::chrono::days>(issued),
              last = floor<std::chrono::days>(until) + std::chrono::days(1);
    const DayRule read = DayRule::parse(times.m_text);
    times.m_problem = read.error();

    if (!times.m_problem.empty())
    {
        return times;
    }

    if (abs(start - approvedOn) > std::chrono::days(kMostDaysOff))
    {
        times.m_problem = "It can count from a day at most 366 days away";
    }

    if (last - approvedOn > std::chrono::days(kMostDaysOff + 2))
    {
        times.m_problem = "It can run for at most 366 days";
    }

    if (!times.m_problem.empty())
    {
        return times;
    }

    times.m_counts = read.countsFromStart();

    for (const DayRule::Part& p : read.parts())
    {
        Part& mine = times.m_parts.emplace_back();

        mine.minutes.assign(p.times.begin(), p.times.end());

        for (const Day d : read.days(p, start, approvedOn - std::chrono::days(1), last))
        {
            mine.days.push_back(std::uint16_t((d - start).count()));
        }
    }

    times.m_problem = times.spacing();
    return times;
}

std::vector<int> RuleTimes::minutesOn(int offset) const
{
    std::vector<int> out;

    for (const Part& p : m_parts)
    {
        if (offset >= 0 && offset <= UINT16_MAX &&
            std::binary_search(p.days.begin(), p.days.end(), std::uint16_t(offset)))
        {
            out.insert(out.end(), p.minutes.begin(), p.minutes.end());
        }
    }

    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool RuleTimes::tooClose(int offset, const std::vector<int>& times, std::optional<int>* before)
{
    for (const int time : times)
    {
        const int at = offset * 1440 + time;

        if (*before && at - **before < kLeastMinutes)
        {
            return true;
        }

        *before = at;
    }

    return false;
}

std::string RuleTimes::spacing() const
{
    const std::vector<Day> all = days();

    if (all.empty())
    {
        return "It has no such day before its last day";
    }

    std::optional<int> before;
    for (const Day day : all)
    {
        const int offset = int((day - m_start).count());
        const std::vector<int> on = minutesOn(offset);

        if (on.size() > kMostADay)
        {
            return "It can run at most 12 times a day";
        }

        if (tooClose(offset, on, &before))
        {
            return "There must be 15 minutes between two runs";
        }
    }

    return {};
}

std::vector<RuleTimes::Day> RuleTimes::days() const
{
    std::vector<Day> out;

    for (const Part& p : m_parts)
    {
        for (const std::uint16_t d : p.days)
        {
            out.push_back(m_start + std::chrono::days(d));
        }
    }

    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

// A change to summer time can move one start past another, or onto it.
std::vector<TimePoint> RuleTimes::startsOn(Day day) const
{
    const year_month_day d(day);
    std::vector<TimePoint> out;

    for (const int m : minutesOn(int((day - m_start).count())))
    {
        out.push_back(
            LocalTime::toUtc({ int(d.year()), int(unsigned(d.month())), int(unsigned(d.day())), m / 60, m % 60, 0 }));
    }

    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::string RuleTimes::describe() const
{
    std::string out = m_text;

    if (!out.empty() && out[0] >= 'a' && out[0] <= 'z')
    {
        out[0] = char(out[0] - 32);
    }

    return m_counts ? out + ", counted from " + writeDay(m_start) : out;
}

std::optional<RuleTimes::Day> RuleTimes::readDay(std::string_view text)
{
    const auto t = text.size() == 10 ? base::Time::parseIso(std::string(text) + "T00:00:00Z")
                                     : std::nullopt; // for impossible dates

    if (!t || writeDay(floor<std::chrono::days>(*t)) != text)
    {
        return std::nullopt;
    }

    return floor<std::chrono::days>(*t);
}

std::string RuleTimes::writeDay(Day day)
{
    return base::Time::toIso(TimePoint(day)).substr(0, 10);
}

RuleTimes::Day RuleTimes::dayOf(TimePoint t)
{
    const LocalDateTime time = LocalTime::fromUtc(t);

    return sys_days(year(time.year) / month(unsigned(time.month)) / day(unsigned(time.day)));
}

} // namespace updraft::fleet
