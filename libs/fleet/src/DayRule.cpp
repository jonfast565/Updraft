#include "updraft/fleet/DayRule.h"

#include "DayRuleParser.h"

#include <algorithm>
#include <bit>
#include <optional>

namespace updraft::fleet
{

using namespace std::chrono;

namespace
{

// The days a part picks, month by month.
class MonthDays
{
public:
    using Day = DayRule::Day;
    using Days = DayRule::Days;
    using Kind = DayRule::Kind;

    MonthDays(const DayRule::Part& part, Day start)
        : m_part(part),
          m_start(start)
    {}

    static bool has(std::uint16_t set, unsigned i) { return (set >> i & 1) != 0; }

    static unsigned weekday(Day d) { return std::chrono::weekday(d).iso_encoding(); }

    static year_month monthOf(Day d)
    {
        const year_month_day ymd(d);
        return ymd.year() / ymd.month();
    }

    static Day first(year_month m) { return sys_days(m / 1); }

    static int length(year_month m) { return int(unsigned((m / last).day())); }

    bool allowed(year_month m) const
    {
        const unsigned i = unsigned(m.month());
        return (!m_part.inMonths || has(m_part.inMonths, i)) && !has(m_part.exceptMonths, i);
    }

    std::vector<Day> of(const std::vector<Days>& groups, year_month m) const
    {
        std::vector<Day> all;

        for (const Days& d : groups)
        {
            if (d.months && !has(d.months, unsigned(m.month())))
            {
                continue;
            }

            const std::vector<Day> found = d.kind == Kind::Weekly  ? weekly(d, m)
                                           : d.kind == Kind::Daily ? daily(d, m)
                                                                   : counted(d, m);
            all.insert(all.end(), found.begin(), found.end());

            for (const int n : d.later)
            {
                for (const Day x : found)
                {
                    all.push_back(x + days(n));
                }
            }
        }

        return all;
    }

private:
    // Weeks count from the first of these days on or after the start: a Saturday start's "every other Friday" is the Friday after.
    std::vector<Day> weekly(const Days& d, year_month m) const
    {
        const int step = std::max(1, d.step > 0 ? d.step : m_part.everyWeeks);
        const std::uint16_t on = d.weekdays ? d.weekdays : std::uint16_t(1u << weekday(m_start));
        Day one = m_start;

        while (!has(on, weekday(one)))
        {
            one += days(1);
        }

        const Day week = one - days(weekday(one) - 1);
        std::vector<Day> out;

        for (int i = 0; i < length(m); ++i)
        {
            if (const Day x = first(m) + days(i); has(on, weekday(x)) && floor<weeks>(x - week).count() % step == 0)
            {
                out.push_back(x);
            }
        }

        return out;
    }

    std::vector<Day> daily(const Days& d, year_month m) const
    {
        std::vector<Day> out;

        for (int i = 0; i < length(m); ++i)
        {
            if (const Day x = first(m) + days(i); (x - m_start).count() % std::max(1, d.step) == 0)
            {
                out.push_back(x);
            }
        }

        return out;
    }

    static void pick(const std::vector<Day>& all, const std::vector<int>& nths, std::vector<Day>* out)
    {
        for (const int n : nths)
        {
            const int at = n > 0 ? n - 1 : int(all.size()) + n;
            if (at >= 0 && at < int(all.size()))
            {
                out->push_back(all[std::size_t(at)]);
            }
        }
    }

    std::vector<Day> counted(const Days& d, year_month m) const
    {
        std::vector<Day> out;
        const int length = MonthDays::length(m);

        if (d.kind == Kind::MonthDays)
        {
            for (const int n : d.nths)
            {
                const int day = n == 0 ? int(unsigned(year_month_day(m_start).day())) : n > 0 ? n : length + 1 + n;
                if (day >= 1)
                {
                    out.push_back(first(m) + days(std::min(day, length) - 1)); // past a month's end is its last day
                }
            }

            return out;
        }

        std::vector<Day> each[8]; // of every weekday; [0]: of all business days

        for (int i = 0; i < length; ++i)
        {
            const Day x = first(m) + days(i);
            each[weekday(x)].push_back(x);

            if (weekday(x) <= 5)
            {
                each[0].push_back(x);
            }
        }

        if (d.kind == Kind::BusinessDays)
        {
            pick(each[0], d.nths, &out);
        }
        else
        {
            for (unsigned w = 1; w <= 7; ++w)
            {
                if (has(d.weekdays, w))
                {
                    pick(each[w], d.nths, &out);
                }
            }
        }

        return out;
    }

    const DayRule::Part& m_part;
    Day m_start;
};

} // namespace

DayRule DayRule::parse(std::string_view text)
{
    DayRule rule;

    DayRuleParser p(text);
    if (!p.rule(&rule.m_parts))
    {
        rule.m_parts.clear();
        rule.m_error = p.message();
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

    return std::any_of(m_parts.begin(), m_parts.end(),
                       [&](const Part& p)
                       {
                           return p.everyMonths > 1 || p.everyWeeks > 1 ||
                                  std::any_of(p.days.begin(), p.days.end(), counts) ||
                                  std::any_of(p.without.begin(), p.without.end(), counts);
                       });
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

    // Months count from the first one that has a day on or after the start: from 15 December, "every other month on the 1st" is 1 January.
    year_month origin = MonthDays::monthOf(start);

    if (part.everyMonths > 1)
    {
        const year_month end = origin + years(4);
        const auto fits = [&](year_month m)
        {
            const auto all = months_.allowed(m) ? months_.of(part.days, m) : std::vector<Day>();
            return std::any_of(all.begin(), all.end(),
                               [start](Day d)
                               {
                                   return d >= start;
                               });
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
