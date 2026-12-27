// +--------------------------------------------------------------------------------------------------+
// | File:        ProgressThrottle.h                                                                  |
// | Description: Limits how often progress is passed on (a database write and an IPC broadcast in    |
// |              the agent): at most one update per interval, except the first one and forced ones   |
// |              (a new phase, the end).                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"
#include "updraft/base/ProgressClock.h"

#include <cstdint>

namespace updraft::base
{

// Limits how often progress is passed on (a database write and an IPC broadcast in the agent): at most one update
// per interval, except the first one and forced ones (a new phase, the end).
class UPDRAFT_BASE_EXPORT ProgressThrottle
{
public:
    explicit ProgressThrottle(int intervalMs = 200, ProgressClock::Now now = {});
    bool due(bool force = false);

    void reset() { m_last = -1; }

private:
    int m_interval;
    ProgressClock::Now m_now;
    std::int64_t m_last = -1;
};

} // namespace updraft::base
