// +--------------------------------------------------------------------------------------------------+
// | File:        MonthDays.h                                                                         |
// | Description: The days a part picks, month by month.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/day_rules/DayRule.h"

#include <bit>

namespace updraft::fleet
{

using namespace std::chrono;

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

    std::vector<Day> of(const std::vector<Days>& groups, year_month m) const;

private:
    // Weeks count from the first of these days on or after the start: a Saturday start's "every other Friday" is the
    // Friday after.
    std::vector<Day> weekly(const Days& d, year_month m) const;

    std::vector<Day> daily(const Days& d, year_month m) const;

    static void pick(const std::vector<Day>& all, const std::vector<int>& nths, std::vector<Day>* out);

    std::vector<Day> numbered(const Days& d, year_month m) const;
    std::vector<Day> counted(const Days& d, year_month m) const;

    const DayRule::Part& m_part;
    Day m_start;
};

} // namespace updraft::fleet
