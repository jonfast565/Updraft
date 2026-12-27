// +--------------------------------------------------------------------------------------------------+
// | File:        StepBytes.h                                                                         |
// | Description: Byte progress across the files of one op (File with many entries, CopyFiles /r),    |
// |              passed to the host throttled.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ProgressThrottle.h"
#include "updraft/uds/OpEnv.h"

#include <cmath>

namespace updraft::uds
{

// Byte progress across the files of one op (File with many entries, CopyFiles /r), passed to the host throttled.
struct StepBytes
{
    OpEnv& env;
    std::int64_t total = 0;
    std::int64_t done = 0;
    base::ProgressThrottle throttle{ 100 };

    void add(std::int64_t n, const std::string& item)
    {
        done += n;

        if (throttle.due())
        {
            env.stepProgress(done, total, item);
        }
    }

    void finish(const std::string& item)
    {
        if (total > 0)
        {
            env.stepProgress(total, total, item);
        }
    }
};

} // namespace updraft::uds
