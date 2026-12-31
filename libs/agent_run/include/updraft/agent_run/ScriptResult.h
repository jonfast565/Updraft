// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptResult.h                                                                      |
// | Description: How a script run ended: exit code, time-out or cancel, and which of its checks      |
// |              passed.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::agent
{

struct UPDRAFT_AGENT_RUN_EXPORT ScriptResult
{
    struct Check
    {
        std::string name;
        bool pass = false;
    };

    bool started = false;
    bool timedOut = false;
    bool cancelled = false;
    bool crashed = false;
    int exitCode = -1;
    std::int64_t bytes = 0; // everything the script printed, sent or not
    bool truncated = false; // more than the cap: the rest was not sent
    std::vector<Check> checks;
    std::string error; // why it did not start (not sent: it may name paths)

    bool checksPass() const;
    // applied when it exited 0 and every check held; otherwise failed with a short code.
    std::string outcome() const;
    std::string code() const; // "" | start | timeout | cancelled | crash | exit | check
};

} // namespace updraft::agent
