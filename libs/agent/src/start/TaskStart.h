// +--------------------------------------------------------------------------------------------------+
// | File:        TaskStart.h                                                                         |
// | Description: Scripts with times of their own.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/agent/ScriptThread.h"
#include "updraft/agent/TrustKeeper.h"

#include <memory>

namespace updraft::agent
{

class TaskRunner;

// Scripts with times of their own.
class TaskStart
{
public:
    static void start(const PartContext& c, std::unique_ptr<TaskRunner>& part, const TrustKeeper& trust,
                      const std::unique_ptr<ScriptThread>& scripts);
};

} // namespace updraft::agent
