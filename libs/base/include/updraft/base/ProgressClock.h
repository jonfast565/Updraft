// +--------------------------------------------------------------------------------------------------+
// | File:        ProgressClock.h                                                                     |
// | Description: One progress tracker for every place that shows an installation's progress (agent,  |
// |              tray, main window, wizard, command-line tools), so they all agree on the fraction,  |
// |              the elapsed time and the time left.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstdint>
#include <functional>
#include <string>

namespace updraft::base
{

// One progress tracker for every place that shows an installation's progress (agent, tray, main window, wizard,
// command-line tools), so they all agree on the fraction, the elapsed time and the time left.
//  - The fraction it reports never goes backwards.
//  - The time left is only given once there is something to go on (some time and some progress). It uses the
//    average rate over the whole run, so bursts do not make it jump and a stall makes it grow. A seed (how long
//    earlier runs took) counts for less and less as real progress comes in.
class UPDRAFT_BASE_EXPORT ProgressClock
{
public:
    using Now = std::function<std::int64_t()>; // milliseconds, monotonic; injectable for tests
    explicit ProgressClock(Now now = {});

    void restart();
    void seedTotalSeconds(double seconds); // e.g. the median of earlier installs; <= 0 clears it
    double update(double fraction);        // returns the fraction to show

    double fraction() const { return m_fraction; }

    std::int64_t elapsedMs() const;
    double remainingSeconds() const; // < 0 while unknown
    std::string timeText() const;    // "0:14 elapsed · about 0:30 left"

    static Now steadyNow();

private:
    Now m_now;
    std::int64_t m_start = 0;
    double m_fraction = 0;
    double m_seed = -1;
    double m_total = -1; // estimate of the whole run, in seconds
};

} // namespace updraft::base
