#include "InstallJobWork.h"

#include "updraft/agent_install/InstallDesk.h"

namespace updraft::agent
{

bool InstallJobWork::holds(const WorkRef& work) const
{
    const InstallJob* job = m_installs->job();

    return job && (work.job ? job->id == work.job : job->spec.logId == work.command);
}

WorkAnswer InstallJobWork::stop(const WorkRef&)
{
    return m_installs->stop();
}

WorkAnswer InstallJobWork::pause(const WorkRef&)
{
    return m_installs->pause();
}

WorkAnswer InstallJobWork::resume(const WorkRef&)
{
    return m_installs->resume();
}

void InstallJobWork::list(base::Json* all) const
{
    const InstallJob* job = m_installs->job();

    if (!job)
    {
        return;
    }

    const bool safe = m_installs->stopRefusal(*job).empty();
    const bool held = job->holding || job->downloadPaused;
    const bool pausable =
        !job->pause && !job->downloadPaused && (job->phase == "download" || (job->phase == "install" && safe));
    base::Json json;

    json.set("command", job->spec.logId)
        .set("job", job->id)
        .set("kind", "install")
        .set("phase", job->phase)
        .set("product", job->spec.product)
        .set("version", job->spec.version)
        .set("action", job->spec.kind)
        .set("state", held         ? "paused"
                      : job->pause ? "pausing"
                                   : "running")
        .set("can", canDo(safe, pausable, job->pause || job->downloadPaused));
    all->push(std::move(json));
}

std::string InstallJobWork::inTheWay() const
{
    return m_installs->job() ? "an install" : "";
}

} // namespace updraft::agent
