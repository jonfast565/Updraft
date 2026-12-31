// +--------------------------------------------------------------------------------------------------+
// | File:        StepName.h                                                                          |
// | Description: The word under which a step of a network boot plan is written.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/NetbootPlan.h"

namespace updraft::agent
{

struct StepName
{
    NetbootPlan::Step s;
    const char* name;
};

} // namespace updraft::agent
