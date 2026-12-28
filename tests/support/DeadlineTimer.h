// +--------------------------------------------------------------------------------------------------+
// | File:        DeadlineTimer.h                                                                     |
// | Description: Says whether a number of milliseconds has passed, and how much is left.             |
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

class DeadlineTimer
{
public:
    explicit DeadlineTimer(std::int64_t ms)
        : m_end(std::chrono::steady_clock::now() + std::chrono::milliseconds(ms))
    {}

    bool hasExpired() const { return std::chrono::steady_clock::now() >= m_end; }

    std::int64_t remainingTime() const
    {
        const auto left =
            std::chrono::duration_cast<std::chrono::milliseconds>(m_end - std::chrono::steady_clock::now()).count();

        return left > 0 ? left : 0;
    }

private:
    std::chrono::steady_clock::time_point m_end;
};

} // namespace updraft::test
