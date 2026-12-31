#include "RestartWork.h"

#include "updraft/agent/RestartKeeper.h"

namespace updraft::agent
{

bool RestartWork::holds(const WorkRef& work) const
{
    return !work.job && m_restarts && m_restarts->holds(work.command);
}

WorkAnswer RestartWork::stop(const WorkRef& work)
{
    return m_restarts->cancel(work.command) ? WorkAnswer{} : WorkAnswer{ "not-stoppable" };
}

} // namespace updraft::agent
