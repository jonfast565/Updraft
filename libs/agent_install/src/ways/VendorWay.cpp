#include "VendorWay.h"

#include "updraft/agent_install/InstallWorker.h"
#include "updraft/agent_install/VendorWork.h"
#include "updraft/model/InstallerSpec.h"

#include <thread>
#include <utility>

namespace updraft::agent
{

void VendorWay::start(InstallJob& job)
{
    if (job.artifact.installer->attended)
    {
        m_tools.course.hold(job, "attended");
        return;
    }

    job.phase = "install";
    m_tools.teller.progress(job, "install", 0,
                            "Running the " + InstallerSpec::typeName(job.artifact.installer->type) + " installer");

    VendorWork work;
    work.spec = *job.artifact.installer;
    work.file = job.pkgPath;
    work.sha = job.artifact.sha256;
    work.size = job.artifact.size;
    work.os = m_tools.config.platform.substr(0, m_tools.config.platform.find('-'));
    work.cancel = &job.cancel;
    work.old = job.spec.kind == "rollback" ? m_tools.vendors.record(job.spec.product) : base::Json();

    if (work.old["installer"]["type"].asString() == "dmg")
    {
        if (work.spec.type != InstallerSpec::Type::Dmg)
        {
            m_tools.course.fail(
                "install", "remove the application by hand first: the older version does not come on a disk image");
            return;
        }

        work.old = {}; // it is replaced, not removed
    }

    work.apps = m_tools.vendors.applications(job.spec.product, m_tools.host.productConfig(job.spec.product));

    auto run = [this, id = job.id, work = std::move(work)]
    {
        const ExternalResult external =
            InstallWorker::runVendor(work, m_tools.teller.workerEvents(m_tools.course, id).line);

        auto report = [this, external](InstallJob& job)
        {
            onDone(job, external);
        };

        m_tools.course.later(id, std::move(report));
    };

    job.thread = std::thread(std::move(run));
}

void VendorWay::onDone(InstallJob& job, const ExternalResult& external)
{
    if (!external.inUse.empty())
    {
        m_tools.course.inUse(job, external);
        return;
    }

    job.application = external.application;
    job.identifier = external.identifier;

    if (external.uninstalled)
    {
        m_tools.vendors.forget(job.spec.product);
        m_tools.host.record("info", job.spec.product, "the installed version was removed by its uninstaller");
    }

    if (external.rebootRequired)
    {
        m_tools.host.log("warn", job.spec.product,
                         "the installer asks for a restart (exit code " + std::to_string(external.exitCode) + ")");
    }

    uds::RunResult result;
    result.ok = external.ok;
    result.error = external.error;

    m_tools.course.installed(job, result);
}

} // namespace updraft::agent
