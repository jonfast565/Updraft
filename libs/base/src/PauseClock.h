// +--------------------------------------------------------------------------------------------------+
// | File:        PauseClock.h                                                                        |
// | Description: The time limit of a child that may be paused: time spent stopped moves the deadline |
// |              on, so only running time counts.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdlib>
#ifndef _WIN32
#include <cstring>
#endif

namespace updraft::base
{

// The time limit of a child that may be paused: time spent stopped moves the deadline on, so only running time counts.
class PauseClock
{
    using Clock = std::chrono::steady_clock;

    static int msLeft(Clock::time_point deadline)
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();

        return left <= 0 ? 0 : int(std::min<long long>(left, 1000));
    }

public:
    explicit PauseClock(int timeoutMs)
        : m_deadline(Clock::now() + std::chrono::milliseconds(timeoutMs))
    {}

    bool expired() const { return !m_stopped && Clock::now() >= m_deadline; }

    int waitMs() const { return m_stopped ? 1000 : msLeft(m_deadline); }

    bool stopped() const { return m_stopped; }

    void stop()
    {
        m_stopped = true;
        m_since = Clock::now();
    }

    void go()
    {
        m_deadline += Clock::now() - m_since;
        m_stopped = false;
    }

private:
    Clock::time_point m_deadline;
    Clock::time_point m_since;
    bool m_stopped = false;
};

} // namespace updraft::base
