// +--------------------------------------------------------------------------------------------------+
// | File:        QueuedFetch.h                                                                       |
// | Description: A fetch command waiting behind a download, with its output number and whether it is |
// |              paused.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/fleet/Fetch.h"

#include <cstdint>
#include <string>

namespace updraft::agent
{

struct UPDRAFT_AGENT_EXPORT QueuedFetch
{
    std::string command;
    fleet::Fetch fetch;
    std::int64_t seq = 0; // the last output number sent for this command ("queued behind ..." is 1)
    bool held = false;    // paused by a signed command: stays in line but does not start (not saved)
};

} // namespace updraft::agent
