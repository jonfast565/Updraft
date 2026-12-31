#include "MonthDays.h"

#include <algorithm>
#include <bit>
#include <iterator>

namespace updraft::fleet
{

using namespace std::chrono;

std::vector<MonthDays::Day> MonthDays::of(const std::vector<Days>& groups, year_month m) const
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

        for (const int count : d.later)
        {
            const auto later = [count](Day day)
            {
                return day + days(count);
            };

            std::transform(found.begin(), found.end(), std::back_inserter(all), later);
        }
    }

    return all;
}

std::vector<MonthDays::Day> MonthDays::weekly(const Days& d, year_month m) const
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
        if (const Day day = first(m) + days(i); has(on, weekday(day)) && floor<weeks>(day - week).count() % step == 0)
        {
            out.push_back(day);
        }
    }

    return out;
}

std::vector<MonthDays::Day> MonthDays::daily(const Days& d, year_month m) const
{
    std::vector<Day> out;

    for (int i = 0; i < length(m); ++i)
    {
        if (const Day day = first(m) + days(i); (day - m_start).count() % std::max(1, d.step) == 0)
        {
            out.push_back(day);
        }
    }

    return out;
}

void MonthDays::pick(const std::vector<Day>& all, const std::vector<int>& nths, std::vector<Day>* out)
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

std::vector<MonthDays::Day> MonthDays::numbered(const Days& d, year_month m) const
{
    std::vector<Day> out;

    const int length = MonthDays::length(m);
    for (const int nth : d.nths)
    {
        int day = nth > 0 ? nth : length + 1 + nth;

        if (nth == 0)
        {
            day = int(unsigned(year_month_day(m_start).day()));
        }

        if (day >= 1)
        {
            out.push_back(first(m) + days(std::min(day, length) - 1)); // past a month's end is its last day
        }
    }

    return out;
}

std::vector<MonthDays::Day> MonthDays::counted(const Days& d, year_month m) const
{
    if (d.kind == Kind::MonthDays)
    {
        return numbered(d, m);
    }

    std::vector<Day> out;
    const int length = MonthDays::length(m);
    std::vector<Day> each[8]; // of every weekday; [0]: of all business days

    for (int i = 0; i < length; ++i)
    {
        const Day day = first(m) + days(i);

        each[weekday(day)].push_back(day);

        if (weekday(day) <= 5)
        {
            each[0].push_back(day);
        }
    }

    if (d.kind == Kind::BusinessDays)
    {
        pick(each[0], d.nths, &out);
        return out;
    }

    for (unsigned w = 1; w <= 7; ++w)
    {
        if (has(d.weekdays, w))
        {
            pick(each[w], d.nths, &out);
        }
    }

    return out;
}

} // namespace updraft::fleet
