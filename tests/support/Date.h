// +--------------------------------------------------------------------------------------------------+
// | File:        Date.h                                                                              |
// | Description: A calendar date with the Qt-like interface the suites use.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/LocalDateTime.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace updraft::test
{

class Date
{
public:
    Date() = default;

    Date(int y, int m, int d)
        : m_y(y),
          m_m(m),
          m_d(d)
    {}

    bool isValid() const { return m_y > 0 && m_m >= 1 && m_m <= 12 && m_d >= 1 && m_d <= 31; }

    int year() const { return m_y; }

    int month() const { return m_m; }

    int day() const { return m_d; }

    int dayOfWeek() const { return base::LocalDateTime{ m_y, m_m, m_d, 12, 0, 0 }.weekday(); }

    Date addDays(int n) const
    {
        const auto ymd = std::chrono::year_month_day(
            std::chrono::sys_days(std::chrono::year_month_day(std::chrono::year(m_y), std::chrono::month(unsigned(m_m)),
                                                              std::chrono::day(unsigned(m_d)))) +
            std::chrono::days(n));

        return Date(int(ymd.year()), int(unsigned(ymd.month())), int(unsigned(ymd.day())));
    }

    friend bool operator==(const Date&, const Date&) = default;

private:
    int m_y = 0;
    int m_m = 0;
    int m_d = 0;
};

} // namespace updraft::test
