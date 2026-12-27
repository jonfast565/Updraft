// +--------------------------------------------------------------------------------------------------+
// | File:        Time.h                                                                              |
// | Description: A time of day with the Qt-like interface the suites use.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"

#include <cstdio>
#include <cstdlib>

namespace updraft::test
{

class Time
{
public:
    Time() = default;

    Time(int h, int m, int s = 0, int ms = 0)
        : m_h(h),
          m_m(m),
          m_s(s),
          m_ms(ms)
    {}

    int hour() const { return m_h; }

    int minute() const { return m_m; }

    int second() const { return m_s; }

    int msec() const { return m_ms; }

    friend bool operator==(const Time&, const Time&) = default;

private:
    int m_h = 0;
    int m_m = 0;
    int m_s = 0;
    int m_ms = 0;
};

} // namespace updraft::test
