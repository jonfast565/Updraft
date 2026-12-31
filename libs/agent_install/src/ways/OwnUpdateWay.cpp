#include "OwnUpdateWay.h"

#include "updraft/agent_install/OwnPackage.h"
#include "updraft/agent_install/ReleaseCheck.h"
#include "updraft/agent_install/SelfUpdate.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/machine_care/ServiceManager.h"

#include <algorithm>

namespace updraft::agent
{

OwnUpdateWay::OwnUpdateWay(const Tools& tools)
    : InstallWay(tools),
      m_ownDebs(tools.db)
{}

void OwnUpdateWay::start(InstallJob& j)
{
    if (m_tools.host.platformFor(j.spec.product) != m_tools.config.platform && OwnPackage::isDeb(m_tools.config))
    {
        phaseWayBack(j);
        return;
    }

    handOff(j);
}

void OwnUpdateWay::fetched(InstallJob& job)
{
    m_ownDebs.note(job.from, job.wayBack, {});
    job.phase = "install";
    handOff(job);
}

void OwnUpdateWay::fetchFailed(InstallJob&, const std::string& why)
{
    noWayBack(why);
}

void OwnUpdateWay::phaseWayBack(InstallJob& j)
{
    if (OwnPackage::debIsHeld(m_tools.config))
    {
        return m_tools.course.fail("install",
                                   std::string("somebody holds the package ") + OwnPackage::kDeb + " at its version");
    }

    if (m_ownDebs.isHere(j.from, cache().path(j.spec.product, j.from)))
    {
        return handOff(j);
    }

    m_tools.teller.progress(j, "resolve", 1, "Looking for " + j.from + ", to be able to go back to it");

    const ProductConfig* pc = m_tools.host.productConfig(j.spec.product);

    const auto verify = [this](const std::string& bytes, const std::string& signature)
    {
        return m_tools.host.verifyRelease(bytes, signature);
    };

    const auto onFound = [this, id = j.id](const base::Result<ApprovedPackage::Found>& found)
    {
        InstallJob* const job = m_tools.course.running(id);

        if (!job)
        {
            return;
        }

        return found ? downloadWayBack(*job, *found) : noWayBack(found.error().message);
    };

    ApprovedPackage(m_tools.host.source(), verify)
        .find({ pc->name, pc->repo, pc->tagPrefix + j.from, j.from, m_tools.host.platformFor(pc->name) }, onFound);
}

void OwnUpdateWay::downloadWayBack(InstallJob& j, const ApprovedPackage::Found& found)
{
    DownloadRequest request;
    request.request = m_tools.host.source().downloadRequest(found.asset);
    request.destPath = cache().path(j.spec.product, j.from);
    request.expectedSize = found.artifact.size;
    request.expectedSha256 = found.artifact.sha256;

    j.wayBack = found.artifact.sha256;
    base::Fs::remove(request.destPath);
    j.phase = "download";
    m_tools.fetch.fetch(request, j.from + ", to be able to go back to it");
}

void OwnUpdateWay::noWayBack(const std::string& why)
{
    m_tools.course.fail("install",
                        "the package of the installed version can't be got, so there would be no way back (" + why +
                            "). Nothing was changed: install the newer .deb by hand");
}

void OwnUpdateWay::handOff(InstallJob& j)
{
    std::string err;
    if (!m_tools.host.selfUpdate().handOff(swapPlan(j), j.id, &err))
    {
        m_tools.course.fail("install", err);
        return;
    }

    if (OwnPackage::isDeb(m_tools.config))
    {
        m_ownDebs.note(j.spec.version, j.artifact.sha256, j.from); // the way back of the update after this one
    }

    m_tools.host.record("info", j.spec.product,
                        "handing " + j.from + " -> " + j.spec.version + " to updraft-swap; restarting");
    m_tools.course.handedOff(j);
}

selfswap::SwapPlan OwnUpdateWay::swapPlan(const InstallJob& j) const
{
    const ProductConfig* pc = m_tools.host.productConfig(j.spec.product);
    selfswap::SwapPlan plan;
    plan.product = j.spec.product;
    plan.package = j.pkgPath;
    plan.sha256 = j.artifact.sha256;
    plan.instDir = pc->installDir;
    plan.from = j.from;
    plan.to = j.spec.version;
    plan.mode = ReleaseCheck::mode(j.from, j.target);
    plan.agentPid = m_tools.config.selfAgentPid == 0 ? base::Process::currentPid()
                                                     : std::max<std::int64_t>(0, m_tools.config.selfAgentPid);
    plan.restartCommand = m_tools.config.selfRestartCommand.empty()
                              ? ServiceManager::here()->restart(m_tools.config.scope)
                              : m_tools.config.selfRestartCommand;
    plan.stopCommand = m_tools.config.selfStopCommand.empty()
                           ? ServiceManager::here()->stopForUpdate(m_tools.config.scope)
                           : m_tools.config.selfStopCommand;
    plan.confirmTimeoutMs = pc->selfSwapTimeoutMs;

    if (m_tools.host.platformFor(j.spec.product) != m_tools.config.platform)
    {
        plan.installer = OwnPackage::installer(m_tools.config);
        plan.previous = OwnPackage::installed(m_tools.config);
    }

    if (OwnPackage::isDeb(m_tools.config) && !plan.installer.empty())
    {
        plan.format = "deb";
        plan.previous = cache().path(j.spec.product, j.from);
    }

    plan.system = m_tools.config.system;
    plan.allowForeignTarget = m_tools.config.allowForeignTarget;
    return plan;
}

} // namespace updraft::agent
