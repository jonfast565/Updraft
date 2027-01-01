#include "StateOpening.h"

#include "updraft/agent/Enrollment.h"
#include "updraft/agent/MachineCopy.h"
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/TrustedPath.h"

namespace updraft::agent
{

bool StateOpening::open(std::string* err)
{
    nameMachine();

    if (!openDatabase(err))
    {
        return false;
    }

    if (!m_around.home.settle())
    {
        return refused(err, m_around.db.lastError());
    }

    m_around.repair.productRecords();
    checkIdentity();

    return restoreAccepted(err);
}

void StateOpening::nameMachine()
{
    if (m_around.config.machineId.empty())
    {
        m_around.config.machineId = base::Platform::machineId();
    }

    if (m_around.config.platform.empty())
    {
        m_around.config.platform = base::Platform::currentPlatformId();
    }
}

bool StateOpening::openDatabase(std::string* err)
{
    // The state directory holds the package cache, journal backups and the self-update hand-off, all of which this
    // (usually privileged) process later trusts: it must be ours alone.
    std::string why;
    if (!base::TrustedPath::makePrivateDir(m_around.config.stateDir, 0700, &why))
    {
        return refused(err, "unsafe state directory: " + why);
    }

    if (!base::Fs::makeDirs(m_around.config.stateDir + "/cache"))
    {
        return refused(err, "cannot create " + m_around.config.stateDir);
    }

    return m_around.db.open(m_around.config.stateDir + "/updraft.db") || refused(err, m_around.db.lastError());
}

// Who this machine is, and whose signatures it goes by.
void StateOpening::checkIdentity()
{
    MachineCopy::remember(m_around.config, MachineCopy::hardware());

    if (MachineCopy::hasOldWork(m_around.config.stateDir))
    {
        m_around.repair.originalsWork();
    }

    if (std::string why; !m_around.link.identity().load(&why))
    {
        m_around.voice.log("error", {}, why); // it goes on without its server, and says so
    }

    m_around.trust.load(); // before anything that needs the machine's id
    m_around.link.open();

    if (!m_around.link.identity().belongsTo(m_around.trust.machineHash()))
    {
        m_around.voice.log(
            "error", {},
            "this machine's key was made for another machine id: it has to join the fleet again (updraftd enroll)");
    }
}

bool StateOpening::restoreAccepted(std::string* err)
{
    if (!m_around.policy.restore())
    {
        return refused(err, "the record of accepted policies is damaged");
    }

    std::string why;
    if (!m_around.catalogue.load(&why) || !m_around.chosen.load(&why))
    {
        return refused(err, why);
    }

    return true;
}

bool StateOpening::refused(std::string* err, const std::string& why)
{
    if (err)
    {
        *err = why;
    }

    return false;
}

} // namespace updraft::agent
