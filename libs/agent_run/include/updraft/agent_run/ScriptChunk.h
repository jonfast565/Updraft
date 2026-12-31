// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptChunk.h                                                                       |
// | Description: One piece of a script's output, in the order it was printed.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/Export.h"

#include <cstdint>
#include <string>

namespace updraft::agent
{

// One piece of a script's output, in the order it was printed. `seq` counts from 1 per run.
struct UPDRAFT_AGENT_RUN_EXPORT ScriptChunk
{
    std::int64_t seq = 0;
    std::string stream; // out | err
    std::string data;
};

} // namespace updraft::agent
