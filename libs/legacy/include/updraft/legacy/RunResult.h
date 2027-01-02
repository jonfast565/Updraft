// +--------------------------------------------------------------------------------------------------+
// | File:        RunResult.h                                                                         |
// | Description: How a program run on an old system ended, where unknown is never a success.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <cstdio>
#include <string>

namespace updraft::legacy
{

struct UPDRAFT_LEGACY_EXPORT RunResult
{
    // Unknown: it was started, but this system cannot say how it ended. Never a success.
    enum class End
    {
        NotStarted,
        Exited,
        TimedOut,
        Unknown
    };
    End end = End::NotStarted;
    int exitCode = -1;
    std::string error;     // why it did not start
    std::string said = {}; // what it came to, where a script gives that back and prints nothing (AppleScript)
};

} // namespace updraft::legacy
