#include "JobAftermath.h"

#include "fleet/FleetSide.h"
#include "Rounds.h"
#include "software/SoftwareChoices.h"

#include "updraft/base/Json.h"

namespace updraft::agent
{

void JobAftermath::ended(const InstallHost::Ended& end)
{
    const std::string& product = end.spec.product;

    m_work->ended({ end.spec.logId, 0 });
    m_work->ended({ {}, end.job });

    if (!end.ok)
    {
        m_software.choices().forgetFailed(product);
    }

    if (end.ok)
    {
        m_software.choices().worked(product);
    }
    else if (end.state == "failed" || end.state == "rolledback")
    {
        m_software.choices().failed(product, end.spec.kind == "uninstall" ? "remove" : "install");
    }

    m_software.changed();
    m_voice.changed();

    // A successful install may free this machine to fetch what was announced for later (the next version, the target
    // it was outside the rollout for). Only an automatic install looks again: a manual one or a rollback is the user's
    // or the health check's decision, and failures never loop.
    m_installs->dropUnwanted();

    if (end.ok && end.spec.automatic && end.spec.kind != "rollback" && end.spec.prestage.empty() &&
        m_installs->queue().empty())
    {
        m_rounds.reevaluate();
    }

    m_fleet.report();
    m_installs->pump();
    m_rounds.idleWhenDone();
}

void JobAftermath::held(const std::string& reason)
{
    m_releases->arm();

    if (reason == "in-use")
    {
        m_rounds.waitForClosing();
    }

    m_fleet.report();
    m_voice.changed();
    m_installs->pump();
    m_rounds.idleWhenDone();
}

void JobAftermath::removed(const InstallHost::Ended& end)
{
    m_work->ended({ end.spec.logId, 0 });
    m_work->ended({ {}, end.job });
    m_chosen.forget(end.spec.product);
    m_software.changed();
    m_voice.changed();
    m_fleet.report();
    m_installs->pump();
    m_rounds.idleWhenDone();
}

void JobAftermath::handedOff(const std::string& product)
{
    m_voice.changed();
    requestRestart(product);
    m_rounds.idleWhenDone();
}

void JobAftermath::requestRestart(const std::string& product)
{
    m_voice.event("restartPending", base::Json().set("product", product));

    if (m_restartHook)
    {
        m_restartHook(product);
    }
}

} // namespace updraft::agent
