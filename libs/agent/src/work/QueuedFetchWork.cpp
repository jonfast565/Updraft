#include "QueuedFetchWork.h"

#include "updraft/agent/FetchDesk.h"
#include "updraft/agent/WorkControl.h"

namespace updraft::agent
{

bool QueuedFetchWork::holds(const WorkRef& work) const
{
    return !work.job && m_fetches->waits(work.command);
}

WorkAnswer QueuedFetchWork::stop(const WorkRef& work)
{
    m_fetches->drop(work.command);
    return {};
}

WorkAnswer QueuedFetchWork::pause(const WorkRef& work)
{
    if (m_fetches->held(work.command))
    {
        return { "already-paused" };
    }

    m_fetches->hold(work.command, true);
    m_control.paused(work.command, true, "queued");
    return {};
}

WorkAnswer QueuedFetchWork::resume(const WorkRef& work)
{
    if (!m_fetches->held(work.command))
    {
        return { "not-paused" };
    }

    m_fetches->hold(work.command, false);
    m_control.paused(work.command, false, "queued");
    m_fetches->next();
    return {};
}

} // namespace updraft::agent
