// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptRunnerRun.h                                                                   |
// | Description: What the script runner gave back in a test: the result and the output chunks as     |
// |              they came.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/agent_run/ScriptResult.h"

#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

struct ScriptRunnerRun
{
    ScriptResult result;
    std::vector<ScriptChunk> chunks;

    std::string all(const std::string& stream) const;
};
