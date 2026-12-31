#include "updraft/agent/AgentEngine.h"

#include "updraft/agent/Catalogue.h"
#include "updraft/agent/MessageKeeper.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/TrustKeeper.h"

#include "updraft/agent/HomeUpdates.h"
#include "updraft/agent/RestartKeeper.h"
#include "updraft/agent/SelfService.h"
#include "updraft/agent/TaskRunner.h"

#include "AttendedInstall.h"
#include "commands/CommandTable.h"
#include "CommandSide.h"
#include "fleet/FleetSide.h"
#include "InstallGrants.h"
#include "InstallOrders.h"
#include "InstallSide.h"
#include "JobAftermath.h"
#include "PolicySide.h"
#include "ReleaseSide.h"
#include "Rounds.h"
#include "SelfUpdateSide.h"
#include "software/SoftwareContext.h"
#include "SoftwareSide.h"
#include "start/PartStarter.h"
#include "start/RunningParts.h"
#include "start/StartRepair.h"
#include "updraft/agent/AgentIo.h"
#include "updraft/agent/MachineCopy.h"
#include "updraft/agent/SoftwareIcons.h"
#include "updraft/agent/SoftwarePortal.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/agent_install/SelfUpdate.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Time.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/github/ReleaseSource.h"
#include "work/WorkTable.h"

#include <utility>

namespace updraft::agent
{

AgentEngine::AgentEngine(AgentConfig config, AgentIo io)
    : m_config(std::move(config)),
      m_access{ std::move(io.metered), std::move(io.relay), std::move(io.machine) },
      m_scheduler(std::make_unique<io::ScopedScheduler>(io.scheduler)),
      m_http(std::make_unique<io::ScopedHttpClient>(io.http)),
      m_client(m_config.github, *m_http),
      m_voice(m_config, m_db),
      m_parts(std::make_unique<RunningParts>())
{
    m_rounds = std::make_unique<Rounds>(Rounds::Around
    {
        m_config,
        m_access,
        m_voice,
        *m_scheduler,
        *m_parts,
        m_fleet,
        m_software,
        m_selfUpdate,
        m_policy,
        m_installs,
        m_releases
    });
    makeCatalogue();
    m_fleet = std::make_unique<FleetSide>(FleetSide::Around
    {
        m_config,
        m_db,
        m_voice,
        *m_scheduler,
        io.http,
        m_access,
        *m_trust,
        *m_rounds,
        m_commands,
        *m_parts,
        m_catalogue,
        m_policy,
        m_installs,
        m_releases,
        m_work
    });
    makeSoftware();
    m_starter = std::make_unique<PartStarter>(
        PartStarter::Around
        {
            m_config,
            m_db,
            m_voice,
            *m_scheduler,
            io.reactor,
            *m_http,
            m_access,
            *m_trust,
            *m_software,
            *m_selfUpdate,
            *m_fleet,
            m_catalogue,
            m_policy,
            m_releases,
            m_work
        },
        *m_parts);
    makeSource();
    makeInstalls();
    m_work =
        WorkTable::make({ m_config, m_voice, *m_scheduler, m_fleet->link(), m_fleet->results(), m_installs, *m_parts });
    m_commandSide = std::make_unique<CommandSide>(
        CommandSide::Around
        {
            *m_rounds,
            *m_software,
            *m_grants,
            *m_orders,
            *m_installs,
            m_fleet->inbox()
        });
    CommandTable::fill(m_commands, { m_config, m_voice, *m_commandSide, *m_work, *m_parts });
    connectVoice();
}

// Whose signatures count, and what the fleet offers.
void AgentEngine::makeCatalogue()
{
    const auto recordTrust = [this](const std::string& level, const std::string& message)
    {
        m_voice.record(level, {}, message);
    };

    m_trust = std::make_unique<TrustKeeper>(m_db, m_config, recordTrust);

    const auto logCatalogue = [this](const std::string& level, const std::string& message)
    {
        m_voice.log(level, {}, message);
    };

    m_catalogue = std::make_unique<Catalogue>(m_db, *m_trust, logCatalogue);
    m_chosen = std::make_unique<Chosen>(m_db);

    const auto fetchIcon = [this](const std::string& path, ReleaseSource::Done<FetchedFile> done)
    {
        m_source->fetchPolicyFile(path, {}, std::move(done));
    };

    const auto announceIcon = [this](const std::string& icon, bool ok)
    {
        m_voice.event("softwareIcon", base::Json().set("icon", icon).set("ok", ok));
    };

    m_icons = std::make_unique<SoftwareIcons>(m_config.stateDir + "/icons", Catalog::beside(m_config.policyPath),
                                              fetchIcon, announceIcon);
}

// What this machine has, and what may be asked of it.
void AgentEngine::makeSoftware()
{
    m_softwareSide =
        std::make_unique<SoftwareSide>(SoftwareSide::Around
        {
            *m_trust,
            *m_rounds,
            *m_fleet,
            m_orders,
            m_installs
        });
    m_software = std::make_unique<SoftwareDesk>(
        SoftwareContext
        {
            m_config,
            m_db,
            m_voice,
            m_fleet->settings(),
            m_catalogue,
            m_chosen,
            m_icons,
            m_installs,
            m_releases,
            m_parts->packages,
            m_policy,
            m_selfUpdate,
            *m_softwareSide
        });
    m_fleet->connect(*m_software);
    m_selfUpdateSide = std::make_unique<SelfUpdateSide>(SelfUpdateSide::Around
    {
        m_voice,
        *m_rounds,
        m_installs
    });
    m_selfUpdate = std::make_unique<SelfUpdate>(m_config, m_db, *m_scheduler, *m_selfUpdateSide);
    m_orders = std::make_unique<InstallOrders>(InstallOrders::Around
    {
        m_config,
        m_db,
        m_software->products(),
        m_software->choices(),
        m_installs,
        m_policy,
        m_releases
    });
    m_grants = std::make_unique<InstallGrants>(m_config, m_voice, m_catalogue, m_software->products());
}

// Where releases come from, and who looks there.
void AgentEngine::makeSource()
{
    m_home = std::make_unique<HomeUpdates>(m_config, m_db, *m_http);

    m_source = m_config.source.kind == "https"
                   ? ReleaseSource::staticHost(m_config.source.url, m_config.source.authorization, *m_http,
                                               m_config.github.userAgent)
                   : ReleaseSource::gitHub(m_client, m_config.policyRepo, m_config.policyRef);

    m_policySide = std::make_unique<PolicySide>(
        PolicySide::Around
        {
            m_voice,
            *m_trust,
            *m_catalogue,
            *m_icons,
            *m_software,
            *m_fleet,
            *m_rounds,
            m_installs
        });
    m_policy = std::make_unique<PolicyDesk>(
        PolicyDesk::Around
        {
            m_config,
            m_db,
            *m_trust,
            *m_catalogue,
            *m_source,
            *m_home,
            m_client
        }, *m_policySide);
}

// Which release this machine gets, and how it comes on it.
void AgentEngine::makeInstalls()
{
    m_aftermath = std::make_unique<JobAftermath>(
        JobAftermath::Around
        {
            m_voice,
            *m_software,
            *m_chosen,
            *m_rounds,
            *m_fleet,
            m_work,
            m_installs,
            m_releases
        });
    m_installSide = std::make_unique<InstallSide>(
        InstallSide::Around
        {
            m_voice,
            *m_trust,
            *m_software,
            *m_chosen,
            *m_grants,
            *m_orders,
            *m_policy,
            *m_source,
            *m_selfUpdate,
            *m_fleet,
            *m_aftermath,
            m_releases
        });
    m_installs = std::make_unique<InstallDesk>(m_config, m_db, *m_http, *m_scheduler, *m_installSide);
    m_releaseSide = std::make_unique<ReleaseSide>(
        ReleaseSide::Around
        {
            m_voice,
            *m_trust,
            *m_software,
            *m_catalogue,
            *m_orders,
            *m_installs,
            *m_rounds
        });
    m_releases = std::make_unique<ReleaseDesk>(
        ReleaseDesk::Around
        {
            m_config,
            m_db,
            *m_trust,
            *m_policy,
            *m_installs,
            *m_scheduler
        }, *m_releaseSide);
}

void AgentEngine::connectVoice()
{
    const auto state = [this]
    {
        return status();
    };

    m_voice.setState(state);

    const auto alsoInLog = [this](const std::string& level, const std::string& product, const std::string& message)
    {
        m_installs->alsoInLog(level, product, message);
    };

    m_voice.setAlso(alsoInLog);
}

SoftwarePortal& AgentEngine::portal() const
{
    return m_software->portal();
}

void AgentEngine::setOpenAppInterval(std::chrono::milliseconds ms)
{
    m_software->window().setCheckEvery(ms);
}

void AgentEngine::setWindowOpener(std::function<std::string()> open)
{
    m_software->window().setOpener(std::move(open));
}

bool AgentEngine::waitsWithSettings() const
{
    return m_fleet->settingsRounds().waits();
}

void AgentEngine::ownFileChanged()
{
    m_fleet->settingsRounds().ownFileChanged();
}

SystemReport::States AgentEngine::systemStates() const
{
    return m_fleet->system().states();
}

void AgentEngine::setSettingsInterval(std::chrono::milliseconds ms)
{
    m_fleet->settingsRounds().setEvery(ms);
}

void AgentEngine::acceptLicense(const std::string& product, const std::string& licence)
{
    m_grants->accept(product, licence);
}

bool AgentEngine::launchInstaller(const std::string& product, const std::string& version, std::string* err)
{
    return AttendedInstall(m_config, m_voice, m_installs, m_releases, m_software->products(), *m_grants)
        .launch(product, version, err);
}

const Trust& AgentEngine::trust() const
{
    return m_trust->trust();
}

const NearbyServer* AgentEngine::nearbyServer() const
{
    return m_fleet->nearby().server();
}

AgentEngine::~AgentEngine()
{
    m_starter->end();
    m_installs.reset(); // stops the running job and waits for it
}

bool AgentEngine::refused(std::string* err, const std::string& why)
{
    if (err)
    {
        *err = why;
    }

    return false;
}

bool AgentEngine::start(std::string* err)
{
    if (m_config.machineId.empty())
    {
        m_config.machineId = base::Platform::machineId();
    }

    if (m_config.platform.empty())
    {
        m_config.platform = base::Platform::currentPlatformId();
    }

    if (!openState(err))
    {
        return false;
    }

    if (!m_home->settle())
    {
        return refused(err, m_db.lastError());
    }

    StartRepair(m_config, m_db, m_voice).productRecords();
    checkIdentity();

    if (!restoreAccepted(err))
    {
        return false;
    }

    m_starter->prepare();
    StartRepair(m_config, m_db, m_voice).interruptedJobs();
    m_software->choices().dropUnfinished();
    m_rounds->open();
    m_orders->rememberFailures();
    m_starter->start();
    m_rounds->begin();
    m_fleet->settingsRounds().begin();

    return true;
}

bool AgentEngine::openState(std::string* err)
{
    // The state directory holds the package cache, journal backups and the self-update hand-off, all of which this
    // (usually privileged) process later trusts: it must be ours alone.
    std::string why;
    if (!base::TrustedPath::makePrivateDir(m_config.stateDir, 0700, &why))
    {
        return refused(err, "unsafe state directory: " + why);
    }

    if (!base::Fs::makeDirs(m_config.stateDir + "/cache"))
    {
        return refused(err, "cannot create " + m_config.stateDir);
    }

    return m_db.open(dbPath()) || refused(err, m_db.lastError());
}

// Who this machine is, and whose signatures it goes by.
void AgentEngine::checkIdentity()
{
    MachineCopy::remember(m_config, MachineCopy::hardware());

    if (MachineCopy::hasOldWork(m_config.stateDir))
    {
        StartRepair(m_config, m_db, m_voice).originalsWork();
    }

    if (std::string why; !m_fleet->link().identity().load(&why))
    {
        m_voice.log("error", {}, why); // it goes on without its server, and says so
    }

    m_trust->load(); // before anything that needs the machine's id

    if (!m_fleet->link().identity().belongsTo(machineHash()))
    {
        m_voice.log(
            "error", {},
            "this machine's key was made for another machine id: it has to join the fleet again (updraftd enroll)");
    }
}

bool AgentEngine::restoreAccepted(std::string* err)
{
    if (!m_policy->restore())
    {
        return refused(err, "the record of accepted policies is damaged");
    }

    std::string why;
    if (!m_catalogue->load(&why) || !m_chosen->load(&why))
    {
        return refused(err, why);
    }

    return true;
}

bool AgentEngine::install(const std::string& product, const std::string& version, std::string* err)
{
    return m_orders->take(Chosen::By::Person, product, version, err);
}

bool AgentEngine::rollback(const std::string& product, const std::string& version, std::string* err)
{
    return m_installs->rollback(product, version, {}, err);
}

bool AgentEngine::cancel(int jobId)
{
    return m_installs->cancel(jobId);
}

void AgentEngine::checkNow()
{
    m_rounds->checkNow();
}

void AgentEngine::reevaluate()
{
    m_rounds->reevaluate();
}

void AgentEngine::setPaused(bool paused)
{
    m_rounds->setPaused(paused);
}

bool AgentEngine::paused() const
{
    return m_rounds->paused();
}

bool AgentEngine::busy() const
{
    return m_rounds->busy();
}

void AgentEngine::setRestartHook(std::function<void(const std::string& product)> hook)
{
    m_aftermath->setRestartHook(std::move(hook));
}

std::string AgentEngine::machineHash() const
{
    return m_trust->machineHash();
}

TaskRunner* AgentEngine::tasks()
{
    return m_parts->tasks.get();
}

MessageKeeper* AgentEngine::messages()
{
    return m_parts->messages.get();
}

SelfService* AgentEngine::selfService()
{
    return m_parts->self.get();
}

RestartKeeper* AgentEngine::restarts()
{
    return m_parts->restarts.get();
}

DeskBroker* AgentEngine::deskBroker()
{
    return m_parts->sessions ? m_parts->sessions->desk() : nullptr;
}

bool AgentEngine::approve(const std::string& product, const std::string& version, const std::string& when,
                          std::string* err)
{
    return m_releases->approve(product, version, when, err);
}

bool AgentEngine::skip(const std::string& product, const std::string& version, std::string* err)
{
    return m_releases->skip(product, version, err);
}

WorkControl& AgentEngine::work() const
{
    return *m_work;
}

AgentAnswers AgentEngine::answers() const
{
    return AgentAnswers({ m_config, m_db, *m_policy, *m_releases, *m_installs, m_fleet->link().identity(), *m_source });
}

base::Json AgentEngine::schedules() const
{
    return AgentAnswers::schedules(m_parts->tasks.get(), m_voice.now());
}

base::Json AgentEngine::status() const
{
    return answers().status(
    {
        m_rounds->paused(), m_rounds->deferralReason(), m_parts->restarts ? m_parts->restarts->view() : base::Json()
    });
}

base::Json AgentEngine::products() const
{
    return answers().products(m_software->products().all());
}

base::Json AgentEngine::history(int limit) const
{
    return answers().history(limit);
}

base::Json AgentEngine::jobs(int limit) const
{
    return answers().jobs(limit);
}

} // namespace updraft::agent
