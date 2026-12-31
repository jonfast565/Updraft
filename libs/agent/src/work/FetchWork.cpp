#include "FetchWork.h"

#include "updraft/agent/FetchDesk.h"
#include "updraft/agent/WorkControl.h"

namespace updraft::agent
{

bool FetchWork::holds(const WorkRef& work) const
{
    return !work.job && m_fetches->running() == work.command;
}

// Ends as failed ("cancelled"); the .part file stays, so a later fetch of the same signed file resumes it.
WorkAnswer FetchWork::stop(const WorkRef&)
{
    m_fetches->cancel();
    return {};
}

WorkAnswer FetchWork::pause(const WorkRef& work)
{
    if (m_fetches->paused())
    {
        return { "already-paused" };
    }

    if (!m_fetches->pause())
    {
        return { "not-pausable" }; // still checking a file already in place
    }

    m_control.paused(work.command, true, "started");
    return {};
}

WorkAnswer FetchWork::resume(const WorkRef& work)
{
    if (!m_fetches->paused())
    {
        return { "not-paused" };
    }

    m_control.paused(work.command, false, "started");
    m_fetches->goOn();
    return {};
}

void FetchWork::list(base::Json* all) const
{
    if (!m_fetches->running().empty())
    {
        all->push(entry(m_fetches->running(), "fetch", m_fetches->paused(), "running", true));
    }
}

} // namespace updraft::agent
