#include "PackageWay.h"

#include "updraft/agent_install/InstallWork.h"
#include "updraft/agent_install/InstallWorker.h"
#include "updraft/agent_install/OwnParts.h"
#include "updraft/agent_install/ReleaseCheck.h"
#include "updraft/agent_run/OpenPrograms.h"

#include <thread>
#include <utility>

namespace updraft::agent
{

void PackageWay::start(InstallJob& j)
{
    const ProductConfig* pc = m_tools.host.productConfig(j.spec.product);

    if (const OwnParts::Part* part = OwnParts::find(j.spec.product); part && part->staysUp)
    {
        j.serviceRan = OpenPrograms::under(pc->installDir);
    }

    InstallWork work
    {
        j.id,
        j.pkgPath,
        j.artifact.sha256,
        j.from,
        pc->installDir,
        m_tools.config.stateDir + "/updraft.db",
        m_tools.config.stateDir,
        ReleaseCheck::mode(j.from, j.target),
        m_tools.config,
        &j.cancel,
        &j.pause
    };

    auto run = [this, work = std::move(work)]
    {
        const InstallWorker::Done done = InstallWorker::run(work, m_tools.teller.workerEvents(m_tools.course, work.id));

        auto report = [this, done](InstallJob& job)
        {
            job.installedIn = done.installedIn;
            job.program = done.program;
            m_tools.course.installed(job, done.result);
        };

        m_tools.course.later(work.id, std::move(report));
    };

    j.thread = std::thread(std::move(run));
}

} // namespace updraft::agent
