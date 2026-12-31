#include "updraft/day_rules/DayRule.h"

#include "DayRuleParser.h"
#include "MonthDays.h"

#include <algorithm>
#include <bit>
#include <iterator>

namespace updraft::fleet
{

using namespace std::chrono;

DayRule DayRule::parse(std::string_view text)
{
    DayRule rule;

    DayRuleParser parser(text);
    if (!parser.rule(&rule.m_parts))
    {
        rule.m_parts.clear();
        rule.m_error = parser.message();
    }

    return rule;
}

bool DayRule::countsFromStart() const
{
    const auto counts = [](const Days& d)
    {
        return d.kind == Kind::Daily    ? d.step > 1
               : d.kind == Kind::Weekly ? d.step > 1 || !d.weekdays
                                        : std::count(d.nths.begin(), d.nths.end(), 0) > 0;
    };

    const auto matches = [&](const Part& p)
    {
        return p.everyMonths > 1 || p.everyWeeks > 1 || std::any_of(p.days.begin(), p.days.end(), counts) ||
               std::any_of(p.without.begin(), p.without.end(), counts);
    };

    return std::any_of(m_parts.begin(), m_parts.end(), matches);
}

// Months count from the first one that has a day on or after the start: from 15 December, "every other month on the
// 1st" is 1 January.
std::chrono::year_month DayRule::firstMonth(const MonthDays& picked, const Part& part, Day start)
{
    const year_month startMonth = MonthDays::monthOf(start);

    if (part.everyMonths <= 1)
    {
        return startMonth;
    }

    const auto counts = [start](Day day)
    {
        return day >= start;
    };

    const year_month end = startMonth + years(4);
    for (year_month month = startMonth; month <= end; month += months(1))
    {
        const auto all = picked.allowed(month) ? picked.of(part.days, month) : std::vector<Day>();
        if (std::any_of(all.begin(), all.end(), counts))
        {
            return month;
        }
    }

    return startMonth;
}

int DayRule::monthsLater(const Part& part)
{
    int most = 0;

    for (const Days& group : part.days)
    {
        for (const int count : group.later)
        {
            most = std::max(most, count / 28 + 1);
        }
    }

    return most;
}

std::optional<DayRule::Day> DayRule::shifted(Day day, Shift shift)
{
    const unsigned weekday = MonthDays::weekday(day);

    if (weekday < 6 || shift == Shift::None)
    {
        return day;
    }

    if (shift == Shift::Skip)
    {
        return std::nullopt;
    }

    if (shift == Shift::Before || (shift == Shift::Nearest && weekday == 6))
    {
        return day - std::chrono::days(weekday - 5);
    }

    return day + std::chrono::days(8 - weekday);
}

std::vector<DayRule::Day> DayRule::daysOf(const MonthDays& picked, const Part& part, std::chrono::year_month month)
{
    std::vector<Day> out;

    const std::vector<Day> without = picked.of(part.without, month);
    for (const Day day : picked.of(part.days, month))
    {
        if (std::find(without.begin(), without.end(), day) != without.end())
        {
            continue;
        }

        if (const auto moved = shifted(day, part.shift))
        {
            out.push_back(*moved);
        }
    }

    return out;
}

std::vector<DayRule::Day> DayRule::days(const Part& part, Day start, Day from, Day to) const
{
    const MonthDays picked(part, start);

    from = std::max(from, start);

    std::vector<Day> out;

    if (to < from)
    {
        return out;
    }

    const auto isAskedFor = [from, to](Day day)
    {
        return day >= from && day <= to;
    };

    const year_month origin = firstMonth(picked, part, start);
    const year_month end = MonthDays::monthOf(to) + months(1);
    for (year_month month = MonthDays::monthOf(from) - months(1 + monthsLater(part)); month <= end; month += months(1))
    {
        const auto since = (month - origin).count();
        if (since < 0 || since % part.everyMonths != 0 || !picked.allowed(month))
        {
            continue;
        }

        const std::vector<Day> all = daysOf(picked, part, month);

        std::copy_if(all.begin(), all.end(), std::back_inserter(out), isAskedFor);
    }

    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

} // namespace updraft::fleet
