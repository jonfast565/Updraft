#include "QueuedPackagesWork.h"

#include "updraft/agent/WorkControl.h"
#include "updraft/agent_work/PackageDesk.h"
#include "updraft/agent_work/PackageRunner.h"

namespace updraft::agent
{

bool QueuedPackagesWork::holds(const WorkRef& work) const
{
    return !work.job && m_packages && m_packages->runner() && m_packages->runner()->waits(work.command);
}

WorkAnswer QueuedPackagesWork::stop(const WorkRef& work)
{
    return m_packages->runner()->remove(work.command) ? WorkAnswer{} : WorkAnswer{ "no-job" };
}

WorkAnswer QueuedPackagesWork::pause(const WorkRef& work)
{
    if (m_packages->runner()->held(work.command))
    {
        return { "already-paused" };
    }

    if (!m_packages->runner()->hold(work.command, true))
    {
        return { "no-job" };
    }

    m_control.paused(work.command, true, "queued");
    return {};
}

WorkAnswer QueuedPackagesWork::resume(const WorkRef& work)
{
    if (!m_packages->runner()->held(work.command))
    {
        return { "not-paused" };
    }

    m_control.paused(work.command, false, "queued");
    m_packages->runner()->hold(work.command, false);
    return {};
}

} // namespace updraft::agent
