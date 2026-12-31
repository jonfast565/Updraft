#include "ScriptWork.h"

#include "updraft/agent/ScriptThread.h"
#include "updraft/base/Process.h"

namespace updraft::agent
{

bool ScriptWork::holds(const WorkRef& work) const
{
    return !work.job && m_scripts && m_scripts->running() == work.command;
}

// Its final result follows when it has ended (failed, "cancelled"); the whole process group goes, paused or not.
WorkAnswer ScriptWork::stop(const WorkRef&)
{
    m_scripts->cancel();
    return {};
}

WorkAnswer ScriptWork::pause(const WorkRef&)
{
    if (!base::Process::canPause())
    {
        return { "cannot-pause" };
    }

    if (m_scripts->paused())
    {
        return { "already-paused" };
    }

    m_scripts->pause(true);
    return { "", true };
}

WorkAnswer ScriptWork::resume(const WorkRef&)
{
    if (!m_scripts->paused())
    {
        return { "not-paused" };
    }

    m_scripts->pause(false);
    return { "", true };
}

void ScriptWork::list(base::Json* all) const
{
    if (m_scripts && !m_scripts->running().empty())
    {
        all->push(entry(m_scripts->running(), "script", m_scripts->paused(), "running", base::Process::canPause()));
    }
}

std::string ScriptWork::inTheWay() const
{
    return m_scripts && !m_scripts->running().empty() ? "a script" : "";
}

} // namespace updraft::agent
