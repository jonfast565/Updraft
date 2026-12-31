// +--------------------------------------------------------------------------------------------------+
// | File:        TaskWork.h                                                                          |
// | Description: A script with times of its own.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Work.h"

#include <memory>
#include <string>

namespace updraft::agent
{

class TaskRunner;

// A script with times of its own. It stays paused until somebody resumes it.
class TaskWork : public Work
{
public:
    explicit TaskWork(const std::unique_ptr<TaskRunner>& tasks)
        : m_tasks(tasks)
    {}

    const char* name() const override { return "scheduled script"; }

    bool holds(const WorkRef& work) const override;
    WorkAnswer stop(const WorkRef& work) override;
    WorkAnswer pause(const WorkRef& work) override;
    WorkAnswer resume(const WorkRef& work) override;

    bool pauseEnds() const override { return false; }

private:
    const std::unique_ptr<TaskRunner>& m_tasks;
};

} // namespace updraft::agent
