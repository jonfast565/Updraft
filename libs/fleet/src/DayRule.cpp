#include "updraft/fleet/DayRule.h"

#include "DayRuleParser.h"
#include "MonthDays.h"

#include <algorithm>
#include <bit>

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

std::vector<DayRule::Day> DayRule::days(const Part& part, Day start, Day from, Day to) const
{
    const MonthDays months_(part, start);
    from = std::max(from, start);
    std::vector<Day> out;

    if (to < from)
    {
        return out;
    }

    // Months count from the first one that has a day on or after the start: from 15 December, "every other month on the
    // 1st" is 1 January.
    year_month origin = MonthDays::monthOf(start);

    if (part.everyMonths > 1)
    {
        const year_month end = origin + years(4);
        const auto fits = [&](year_month m)
        {
            const auto all = months_.allowed(m) ? months_.of(part.days, m) : std::vector<Day>();
            auto matches = [start](Day d)
            {
                return d >= start;
            };

            return std::any_of(all.begin(), all.end(), std::move(matches));
        };

        for (year_month m = origin; m <= end; m += months(1))
        {
            if (fits(m))
            {
                origin = m;
                break;
            }
        }
    }

    int later = 0; // the farthest a day can be from the month that has it

    for (const Days& d : part.days)
    {
        for (const int n : d.later)
        {
            later = std::max(later, n / 28 + 1);
        }
    }

    const year_month end = MonthDays::monthOf(to) + months(1);
    for (year_month m = MonthDays::monthOf(from) - months(1 + later); m <= end; m += months(1))
    {
        const auto since = (m - origin).count();
        if (since < 0 || since % part.everyMonths != 0 || !months_.allowed(m))
        {
            continue;
        }

        const std::vector<Day> drop = months_.of(part.without, m);
        for (Day d : months_.of(part.days, m))
        {
            if (std::find(drop.begin(), drop.end(), d) != drop.end())
            {
                continue;
            }

            if (const unsigned w = MonthDays::weekday(d); w >= 6)
            {
                if (part.shift == Shift::Skip)
                {
                    continue;
                }

                if (part.shift == Shift::Before || (part.shift == Shift::Nearest && w == 6))
                {
                    d -= std::chrono::days(w - 5);
                }
                else if (part.shift != Shift::None)
                {
                    d += std::chrono::days(8 - w);
                }
            }

            if (d >= from && d <= to)
            {
                out.push_back(d);
            }
        }
    }

    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

} // namespace updraft::fleet
