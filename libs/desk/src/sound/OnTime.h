// +--------------------------------------------------------------------------------------------------+
// | File:        OnTime.h                                                                            |
// | Description: How long something was on, in all.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Frame.h"

#include <chrono>

namespace updraft::desk
{

// How long something was on, in all.
class OnTime
{
public:
    void set(bool on)
    {
        if (on == m_on)
        {
            return;
        }

        m_on = on;
        m_before += on ? Clock::duration{} : Clock::now() - m_since;
        m_since = Clock::now();
    }

    bool on() const { return m_on; }

    int seconds() const // one at least, if it was on at all
    {
        const auto all = m_before + (m_on ? Clock::now() - m_since : Clock::duration{});

        return int(std::chrono::ceil<std::chrono::seconds>(all).count());
    }

private:
    bool m_on = false;
    Clock::time_point m_since{};
    Clock::duration m_before{};
};

} // namespace updraft::desk
