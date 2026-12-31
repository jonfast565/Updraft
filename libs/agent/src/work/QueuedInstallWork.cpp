#include "QueuedInstallWork.h"

#include "updraft/agent/WorkControl.h"
#include "updraft/agent_install/InstallDesk.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

bool QueuedInstallWork::holds(const WorkRef& work) const
{
    const InstallJob* job = m_installs->job();
    if (work.job || (job && job->spec.logId == work.command))
    {
        return false;
    }

    const auto isIt = [&](const InstallSpec& waiting)
    {
        return waiting.logId == work.command;
    };

    return std::ranges::any_of(m_installs->queue(), isIt);
}

WorkAnswer QueuedInstallWork::stop(const WorkRef& work)
{
    m_installs->drop(work.command);
    m_cancelled(work.command);
    return {};
}

WorkAnswer QueuedInstallWork::pause(const WorkRef& work)
{
    InstallSpec* spec = m_installs->queued(work.command);

    if (spec->held)
    {
        return { "already-paused" };
    }

    spec->held = true;
    m_control.paused(work.command, true, "queued");
    return {};
}

WorkAnswer QueuedInstallWork::resume(const WorkRef& work)
{
    InstallSpec* spec = m_installs->queued(work.command);

    if (!spec->held)
    {
        return { "not-paused" };
    }

    spec->held = false;
    m_control.paused(work.command, false, "queued");
    m_installs->pump();
    return {};
}

void QueuedInstallWork::list(base::Json* all) const
{
    for (const InstallSpec& waiting : m_installs->queue())
    {
        if (!waiting.logId.empty())
        {
            all->push(entry(waiting.logId, "install", waiting.held, "queued", true)
                          .set("product", waiting.product)
                          .set("version", waiting.version)
                          .set("action", waiting.kind));
        }
    }
}

} // namespace updraft::agent
