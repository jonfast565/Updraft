#include "TaskWork.h"

#include "updraft/agent/TaskRunner.h"

namespace updraft::agent
{

bool TaskWork::holds(const WorkRef& work) const
{
    return !work.job && m_tasks && m_tasks->holds(work.command);
}

// No more runs. One that is under way has an id of its own and goes on.
WorkAnswer TaskWork::stop(const WorkRef& work)
{
    return m_tasks->stop(work.command) ? WorkAnswer{} : WorkAnswer{ "no-job" };
}

WorkAnswer TaskWork::pause(const WorkRef& work)
{
    return m_tasks->pause(work.command, true) ? WorkAnswer{} : WorkAnswer{ "already-paused" };
}

WorkAnswer TaskWork::resume(const WorkRef& work)
{
    return m_tasks->pause(work.command, false) ? WorkAnswer{} : WorkAnswer{ "not-paused" };
}

} // namespace updraft::agent
