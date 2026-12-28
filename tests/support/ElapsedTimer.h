// +--------------------------------------------------------------------------------------------------+
// | File:        ElapsedTimer.h                                                                      |
// | Description: Measures milliseconds since it was started, on the steady clock, like               |
// |              QElapsedTimer.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace updraft::test
{

class ElapsedTimer
{
public:
    using Clock = std::chrono::steady_clock;

    void start()
    {
        m_start = Clock::now();
        m_valid = true;
    }

    std::int64_t restart()
    {
        const std::int64_t ms = elapsed();

        start();
        return ms;
    }

    void invalidate() { m_valid = false; }

    bool isValid() const { return m_valid; }

    std::int64_t elapsed() const
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - m_start).count();
    }

    std::int64_t nsecsElapsed() const
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - m_start).count();
    }

    bool hasExpired(std::int64_t ms) const { return elapsed() > ms; }

private:
    Clock::time_point m_start = Clock::now();
    bool m_valid = false;
};

} // namespace updraft::test
