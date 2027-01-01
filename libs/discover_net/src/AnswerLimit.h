// +--------------------------------------------------------------------------------------------------+
// | File:        AnswerLimit.h                                                                       |
// | Description: How many answers leave in a second: a burst for a building that comes back from a   |
// |              power cut, then a steady few.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <chrono>

namespace updraft::discover
{

// How many answers leave in a second: a burst for a building that comes back from a power cut, then a steady few.
// Whoever gets none asks again a moment later.
class AnswerLimit
{
public:
    using TimePoint = std::chrono::steady_clock::time_point;
    static constexpr double kBurst = 200;
    static constexpr double kPerSecond = 50;

    bool take(TimePoint now);

private:
    double m_left = kBurst;
    TimePoint m_last{};
};

} // namespace updraft::discover
