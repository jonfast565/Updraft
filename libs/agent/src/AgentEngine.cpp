#include "updraft/agent/AgentEngine.h"

#include "updraft/agent/ReportOutbox.h"

#include "updraft/agent/BundleRunner.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/MachineReports.h"
#include "updraft/agent/MessageKeeper.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent/WorkControl.h"
#include "updraft/machine_care/AdminTerms.h"

#include "updraft/agent/FetchDesk.h"
#include "updraft/agent/HomeUpdates.h"
#include "updraft/agent/RestartKeeper.h"
#include "updraft/agent/SelfService.h"
#include "updraft/agent/TaskRunner.h"

#include "AttendedInstall.h"
#include "commands/CommandTable.h"
#include "CommandSide.h"
#include "fleet/CommandInbox.h"
#include "fleet/CommandResults.h"
#include "fleet/FleetLink.h"
#include "fleet/MachineState.h"
#include "fleet/NearbyDesk.h"
#include "fleet/SettingsRounds.h"
#include "fleet/SystemDesk.h"
#include "InstallGrants.h"
#include "InstallOrders.h"
#include "InstallSide.h"
#include "PolicySide.h"
#include "ReleaseSide.h"
#include "SelfUpdateSide.h"
#include "software/AssignedKeeper.h"
#include "software/OwnWindow.h"
#include "software/ProductList.h"
#include "software/SoftwareChoices.h"
#include "software/SoftwareContext.h"
#include "software/SystemSoftware.h"
#include "SoftwareSide.h"
#include "start/AccountStart.h"
#include "start/BundleStart.h"
#include "start/FetchStart.h"
#include "start/MessageStart.h"
#include "start/NetbootStart.h"
#include "start/PackageStart.h"
#include "start/PartContext.h"
#include "start/ReportStart.h"
#include "start/RestartStart.h"
#include "start/RunningParts.h"
#include "start/ScriptStart.h"
#include "start/SelfServiceStart.h"
#include "start/SessionStart.h"
#include "start/StartRepair.h"
#include "start/TaskStart.h"
#include "start/TelemetryStart.h"
#include "start/VmStart.h"
#include "updraft/agent/AgentIo.h"
#include "updraft/agent/GeneralCommands.h"
#include "updraft/agent/InstallCommands.h"
#include "updraft/agent/JobCommand.h"
#include "updraft/agent/MachineCopy.h"
#include "updraft/agent/ScriptThread.h"
#include "updraft/agent/SessionCommands.h"
#include "updraft/agent/SoftwareIcons.h"
#include "updraft/agent/SoftwarePortal.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/agent_install/InstallJob.h"
#include "updraft/agent_install/InstallSpec.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/agent_install/SelfUpdate.h"
#include "updraft/agent_run/CommandReports.h"
#include "updraft/agent_run/OpenPrograms.h"
#include "updraft/agent_sessions/LiveSessions.h"
#include "updraft/agent_work/NetbootDesk.h"
#include "updraft/agent_work/PackageDesk.h"
#include "updraft/agent_work/VmDesk.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Time.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/model/Policy.h"
#include "work/WorkTable.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

using Version = base::Version;

AgentEngine::AgentEngine(AgentConfig config, AgentIo io)
    : m_config(std::move(config)),
      m_access{ std::move(io.metered), std::move(io.relay), std::move(io.machine) },
      m_sharedHttp(io.http),
      m_scheduler(std::make_unique<io::ScopedScheduler>(io.scheduler)),
      m_reactor(io.reactor),
      m_http(std::make_unique<io::ScopedHttpClient>(io.http)),
      m_client(m_config.github, *m_http),
      m_voice(m_config, m_db),
      m_timer(*m_scheduler),
      m_selfUpdateSide(std::make_unique<SelfUpdateSide>(*this)),
      m_selfUpdate(std::make_unique<SelfUpdate>(m_config, m_db, *m_scheduler, *m_selfUpdateSide)),
      m_openTimer(*m_scheduler),
      m_parts(std::make_unique<RunningParts>())
{
    makeCatalogue();
    makeLink();
    makeSettings();
    makeSoftware();
    makeInbox();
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
    m_parts->fetches = FetchStart::make(*m_context, *m_http);
    makeSource();
    connectTimers();
    m_installSide = std::make_unique<InstallSide>(*this);
    m_installs = std::make_unique<InstallDesk>(m_config, m_db, *m_http, *m_scheduler, *m_installSide);
    m_releaseSide = std::make_unique<ReleaseSide>(*this);

    const ReleaseDesk::Around around
    {
        m_config,
        m_db,
        *m_trust,
        *m_policy,
        *m_installs,
        *m_scheduler
    };

    m_releases = std::make_unique<ReleaseDesk>(around, *m_releaseSide);
    m_work = WorkTable::make({ m_config, m_voice, *m_scheduler, *m_link, *m_results, m_installs, *m_parts });
    m_commandSide = std::make_unique<CommandSide>(*this);
    CommandTable::fill(m_commands, { m_config, m_voice, *m_commandSide, *m_work, *m_parts });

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

void AgentEngine::makeCatalogue()
{
    const auto recordTrust = [this](const std::string& level, const std::string& message)
    {
        record(level, {}, message);
    };

    m_trust = std::make_unique<TrustKeeper>(m_db, m_config, recordTrust);

    const auto logCatalogue = [this](const std::string& level, const std::string& message)
    {
        log(level, {}, message);
    };

    m_catalogue = std::make_unique<Catalogue>(m_db, *m_trust, logCatalogue);
    m_chosen = std::make_unique<Chosen>(m_db);

    const auto fetchIcon = [this](const std::string& path, ReleaseSource::Done<FetchedFile> done)
    {
        m_source->fetchPolicyFile(path, {}, std::move(done));
    };

    const auto announceIcon = [this](const std::string& icon, bool ok)
    {
        emitEvent("softwareIcon", base::Json().set("icon", icon).set("ok", ok));
    };

    m_icons = std::make_unique<SoftwareIcons>(m_config.stateDir + "/icons", Catalog::beside(m_config.policyPath),
                                              fetchIcon, announceIcon);
}

void AgentEngine::makeSoftware()
{
    m_softwareSide = std::make_unique<SoftwareSide>(*this);
    m_software = std::make_unique<SoftwareDesk>(
        SoftwareContext
        {
            m_config,
            m_db,
            m_voice,
            m_settings,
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

// The line to the fleet server, and what goes over it.
void AgentEngine::makeLink()
{
    FleetLink::Host host;

    host.fields = [this]
    {
        return m_state->fields();
    };

    host.lacks = [this]
    {
        return m_state->lacks();
    };

    host.answered = [this](const base::Json& answer)
    {
        serverAnswered(answer);
    };

    host.commands = [this](const base::Json& envelopes)
    {
        m_inbox->take(envelopes);
    };

    host.trustTaken = [this](bool newer)
    {
        m_nearby->share();

        if (newer)
        {
            m_parts->reports->trust(); // only then: what is queued here goes out at once
        }
    };

    host.mayListen = [this]
    {
        return !metered();
    };

    host.hinted = [this](std::optional<std::chrono::steady_clock::time_point> check)
    {
        hinted(check);
    };

    m_link = std::make_unique<FleetLink>(
        FleetLink::Around
        {
            m_config,
            m_db,
            m_voice,
            *m_scheduler,
            m_sharedHttp,
            *m_trust
        }, std::move(host));
    m_results = std::make_unique<CommandResults>(m_config, *m_link, m_installs);
    m_nearby = std::make_unique<NearbyDesk>(m_config, m_voice, *m_scheduler, *m_trust, *m_link, m_installs);
    m_context = std::make_unique<PartContext>(
        PartContext
        {
            m_config,
            m_db,
            m_voice,
            *m_scheduler,
            *m_link,
            *m_results,
            m_parts->told,
            m_work
        });
}

void AgentEngine::makeInbox()
{
    CommandInbox::Host host;

    host.checking = [this]
    {
        return m_policy->checking();
    };

    host.checkSoon = [this]
    {
        checkSoon();
    };

    m_inbox = std::make_unique<CommandInbox>(
        m_db, m_config, CommandInbox::Around
        {
            *m_trust,
            m_voice,
            *m_link,
            *m_results,
            m_commands,
            m_parts->told
        },
        std::move(host));
    m_state = std::make_unique<MachineState>(
        MachineState::Around
        {
            m_config,
            m_db,
            *m_link,
            *m_trust,
            *m_settings,
            m_access.relay,
            m_inbox,
            m_catalogue,
            m_policy,
            m_releases,
            m_parts->sessions,
            m_parts->self,
            m_parts->adminTerms
        },
        m_software->products());
}

// Settings: the fleet's, this machine's own, and how the operating system follows them.
void AgentEngine::makeSettings()
{
    const auto recordSettings = [this](const std::string& level, const std::string& message)
    {
        record(level, {}, message);
    };

    m_settings = std::make_unique<CentralSettings>(m_config, recordSettings);
    m_system = std::make_unique<SystemDesk>(SystemDesk::Around
    {
        m_config,
        m_voice,
        *m_scheduler,
        *m_link,
        *m_settings,
        m_parts->reports,
        m_access.machine,
        m_access.system
    });

    const auto idle = [this]
    {
        return !busy() && !(m_parts->sessions && m_parts->sessions->active()) && m_work->inTheWay().empty();
    };

    m_rounds = std::make_unique<SettingsRounds>(
        SettingsRounds::Around
        {
            m_config,
            m_voice,
            *m_scheduler,
            *m_trust,
            *m_link,
            *m_settings,
            *m_system
        }, idle);
}

void AgentEngine::serverAnswered(const base::Json& answer)
{
    if (m_rounds->answered(answer))
    {
        m_software->changed();
        checkSoon(); // what is assigned may have been published a moment ago
    }

    if (m_parts->self)
    {
        m_parts->self->advised(answer);
    }

    m_link->renew(answer["certificate"]);

    if (m_parts->sessions)
    {
        m_parts->sessions->take(answer["tickets"]);
    }
}

// A check that began after the hint has found what it was about; one that is under way may have looked too early. Every
// check ends with a report.
void AgentEngine::hinted(std::optional<std::chrono::steady_clock::time_point> check)
{
    if (!check || m_policy->began() > *check || m_selfUpdate->holding())
    {
        return m_link->outbox().flushFresh();
    }

    if (m_policy->checking())
    {
        m_policy->lookAgain();
    }
    else
    {
        checkNow();
    }
}

void AgentEngine::checkSoon()
{
    const auto check = [this]
    {
        checkNow();
    };

    m_scheduler->post(check);
}

bool AgentEngine::metered() const
{
    return m_config.deferOnMetered && m_access.metered && m_access.metered();
}

bool AgentEngine::waitsWithSettings() const
{
    return m_rounds->waits();
}

void AgentEngine::ownFileChanged()
{
    m_rounds->ownFileChanged();
}

SystemReport::States AgentEngine::systemStates() const
{
    return m_system->states();
}

void AgentEngine::setSettingsInterval(std::chrono::milliseconds ms)
{
    m_rounds->setEvery(ms);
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

void AgentEngine::setPauseCheckEvery(std::chrono::milliseconds every)
{
    m_work->setCheckEvery(every);
}

const NearbyServer* AgentEngine::nearbyServer() const
{
    return m_nearby->server();
}

void AgentEngine::makeSource()
{
    m_home = std::make_unique<HomeUpdates>(m_config, m_db, *m_http);

    m_source = m_config.source.kind == "https"
                   ? ReleaseSource::staticHost(m_config.source.url, m_config.source.authorization, *m_http,
                                               m_config.github.userAgent)
                   : ReleaseSource::gitHub(m_client, m_config.policyRepo, m_config.policyRef);

    m_policySide = std::make_unique<PolicySide>(*this);

    const PolicyDesk::Around around
    {
        m_config,
        m_db,
        *m_trust,
        *m_catalogue,
        *m_source,
        *m_home,
        m_client
    };

    m_policy = std::make_unique<PolicyDesk>(around, *m_policySide);
}

void AgentEngine::connectTimers()
{
    const auto onCheckDue = [this]
    {
        if (packageWork())
        {
            packageWork()->upkeep(base::Time::now());
        }

        if (!m_paused)
        {
            checkNow();
        }

        scheduleNext();
    };

    m_timer.setCallback(onCheckDue);

    const auto onOpenAppsDue = [this]
    {
        watchOpenApps();
    };

    m_openTimer.setCallback(onOpenAppsDue);
}

AgentEngine::~AgentEngine()
{
    m_nearby->end();
    m_parts->netboot.reset();
    m_parts->packages.reset();
    m_parts->vms.reset();
    m_parts->reports.reset();
    m_system->end();
    m_parts->self.reset();
    m_parts->adminTerms.reset();
    m_parts->accountKeeper.reset();
    m_parts->sessions.reset();
    m_parts->bundles.reset();
    m_parts->scripts.reset();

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

    m_parts->reports = TelemetryStart::make(
        *m_context, { *m_trust, *m_system, *m_software, m_catalogue, m_parts->packages, m_parts->vms },
        { m_access.posture, m_access.disks, m_access.accounts }); // before anything that has something to tell
    m_parts->told = ReportStart::make(*m_context);
    m_parts->scripts = ScriptStart::make(*m_context);
    StartRepair(m_config, m_db, m_voice).interruptedJobs();
    m_software->choices().dropUnfinished();
    m_started = true;
    m_orders->rememberFailures();
    startParts();
    m_timer.start(std::chrono::milliseconds(m_config.startupDelayMs));
    m_releases->start();
    m_openTimer.start(m_software->window().usually());

    m_rounds->begin();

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

    if (std::string why; !m_link->identity().load(&why))
    {
        log("error", {}, why); // it goes on without its server, and says so
    }

    m_trust->load(); // before anything that needs the machine's id

    if (!m_link->identity().belongsTo(machineHash()))
    {
        log("error", {},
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

void AgentEngine::startParts()
{
    m_selfUpdate->resume();
    m_software->products().refresh();
    m_parts->fetches->resume();
    NetbootStart::start(*m_context, m_parts->netboot, m_reactor, m_parts->vms);
    m_nearby->begin();
    PackageStart::start(*m_context, m_parts->packages, m_access.packageTools, *m_software, m_catalogue, m_policy,
                        m_releases);
    VmStart::start(*m_context, m_parts->vms, m_parts->reports);
    SessionStart::start(*m_context, m_parts->sessions, *m_trust, m_access.relay, m_access.machine);
    RestartStart::start(*m_context, m_parts->restarts, m_access.restarter);
    TaskStart::start(*m_context, m_parts->tasks, *m_trust, m_parts->scripts);
    MessageStart::start(*m_context, m_parts->messages);
    startPersonal();
    m_system->begin();
    BundleStart::start(*m_context, m_parts->bundles, m_parts->vms);

    if (m_config.wakeSend)
    {
        m_parts->wakeSender = std::make_unique<WakeSender>(*m_scheduler, m_access.wakeTo);
    }

    m_link->join();
    m_link->listen();
}

// Its accounts, and what whoever sits at it may do.
void AgentEngine::startPersonal()
{
    const auto termsChanged = [this]
    {
        m_parts->reports->accountsChanged();
        m_state->reportTerms();

        if (m_parts->self)
        {
            m_parts->self->rights().changed();
        }
    };

    m_parts->accountKeeper = AccountStart::makeKeeper(*m_context, m_access.accounts, m_parts->reports);
    m_parts->adminTerms = AccountStart::makeTerms(*m_context, m_parts->accountKeeper, termsChanged);
    SelfServiceStart::start(*m_context, m_parts->self,
                            {
                                m_parts->restarts, m_parts->adminTerms, m_access.accounts, m_access.machine,
                                m_access.disks, m_access.mayChangeAccounts
                            });
}

// The machine as a whole: when something of it changed.
void AgentEngine::reportState()
{
    m_parts->reports->all();
    m_state->reportTerms();
    m_software->assigned().report();
    m_state->report();
}

void AgentEngine::requestRestart(const std::string& product)
{
    emitEvent("restartPending", base::Json().set("product", product));

    if (m_restartHook)
    {
        m_restartHook(product);
    }
}

void AgentEngine::scheduleNext()
{
    double base = m_config.checkIntervalMinutes * 60000.0;

    // Waiting for an unmetered network: look again soon rather than a whole interval later. (A maintenance window or a
    // schedule needs no network: the due timer wakes the agent when it opens.)
    if (deferralReason() == "metered connection")
    {
        base = std::min(base, 15 * 60000.0);
    }

    const double j = m_config.jitterPercent / 100.0;
    const double factor = 1.0 + std::uniform_real_distribution<double>(-1.0, 1.0)(m_random) * j;

    m_timer.start(std::chrono::milliseconds(std::int64_t(std::min<double>(base * factor, 2.0e9))));
}

void AgentEngine::setPaused(bool p)
{
    m_paused = p;
    m_voice.changed();
}

void AgentEngine::checkNow()
{
    if (m_selfUpdate->holding())
    {
        m_checkWhenSettled = true; // the other parts of Updraft would otherwise wait a whole interval for their update
        return;
    }

    if (m_policy->checking() || !m_started)
    {
        return;
    }

    m_software->products().lookAgain();
    m_policy->check();
}

std::string AgentEngine::deferralReason() const
{
    if (m_paused)
    {
        return "paused";
    }

    if (!m_config.maintenanceWindow.contains(m_voice.now()))
    {
        return "outside the maintenance window";
    }

    if (metered())
    {
        return "metered connection";
    }

    return {};
}

bool AgentEngine::downloadsBlocked() const
{
    return m_paused || (metered());
}

// Looks for an application that kept its update waiting and is closed now.
void AgentEngine::watchOpenApps()
{
    const auto waiting = [this](const ProductConfig& pc)
    {
        return m_releases->pending(pc.name).reason() == "in-use";
    };

    const auto closed = [&](const ProductConfig& pc)
    {
        return waiting(pc) && !OpenPrograms::under(m_releases->pending(pc.name).text("app"));
    };

    const std::vector<ProductConfig> all = m_software->products().all();

    if (!busy() && !downloadsBlocked() && std::ranges::any_of(all, closed))
    {
        reevaluate();
    }

    m_software->window().bringBack();

    if (std::ranges::any_of(all, waiting) || m_software->window().due())
    {
        m_openTimer.start(m_software->window().checkEvery());
    }
}

void AgentEngine::reevaluate()
{
    if (!m_started || m_policy->checking() || m_selfUpdate->holding())
    {
        return;
    }

    const auto stored = m_policy->stored();
    if (stored && stored->refusal(m_config.minPolicySerial, m_voice.now()).empty())
    {
        applyPolicy(*stored);
    }
}

void AgentEngine::applyPolicy(const Policy& policy)
{
    const std::string deferral = deferralReason();

    if (!deferral.empty() && deferral != "paused" && deferral != m_lastDeferral)
    {
        log("info", {}, "automatic installs deferred: " + deferral);
    }

    m_lastDeferral = deferral;

    const bool blocked = downloadsBlocked();

    m_software->products().refresh(); // a grant ends by itself

    m_releases->apply(policy, deferral, blocked);

    if (PackageProducts* products = m_parts->packages ? m_parts->packages->products() : nullptr)
    {
        products->setProducts(m_software->products().ofSystem());

        const auto fleet = [this](const ProductConfig& pc)
        {
            return m_releases->context(pc);
        };

        products->apply(policy, fleet, { deferral, m_voice.now(), m_config.checkIntervalMinutes });
    }

    m_software->assigned().follow();
    m_releases->arm();
    reportState();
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

bool AgentEngine::enqueue(const InstallSpec& spec, std::string* err)
{
    return m_installs->enqueue(spec, err);
}

bool AgentEngine::busy() const
{
    return m_installs->busy() || m_policy->checking();
}

void AgentEngine::idleWhenDone()
{
    if (!busy())
    {
        m_voice.idle();
    }
}

void AgentEngine::onJobEnded(const InstallHost::Ended& end)
{
    const std::string& product = end.spec.product;

    m_work->ended({ end.spec.logId, 0 });
    m_work->ended({ {}, end.job });

    if (!end.ok)
    {
        m_software->choices().forgetFailed(product);
    }

    if (end.ok)
    {
        m_software->choices().worked(product);
    }
    else if (end.state == "failed" || end.state == "rolledback")
    {
        m_software->choices().failed(product, end.spec.kind == "uninstall" ? "remove" : "install");
    }

    m_software->changed();
    m_voice.changed();

    // A successful install may free this machine to fetch what was announced for later (the next version, the target
    // it was outside the rollout for). Only an automatic install looks again: a manual one or a rollback is the user's
    // or the health check's decision, and failures never loop.
    m_installs->dropUnwanted();

    if (end.ok && end.spec.automatic && end.spec.kind != "rollback" && end.spec.prestage.empty() &&
        m_installs->queue().empty())
    {
        reevaluate();
    }

    reportState();
    m_installs->pump();
    idleWhenDone();
}

void AgentEngine::onJobHeld(const std::string& reason)
{
    m_releases->arm();

    if (reason == "in-use")
    {
        m_software->window().bringBack();
        m_openTimer.start(m_software->window().checkEvery());
    }

    reportState();
    m_voice.changed();
    m_installs->pump();
    idleWhenDone();
}

void AgentEngine::onRemoved(const InstallHost::Ended& end)
{
    m_work->ended({ end.spec.logId, 0 });
    m_work->ended({ {}, end.job });
    m_chosen->forget(end.spec.product);
    m_software->changed();
    m_voice.changed();
    reportState();
    m_installs->pump();
    idleWhenDone();
}

void AgentEngine::onHandedOff(const std::string& product)
{
    m_voice.changed();
    requestRestart(product);
    idleWhenDone();
}

std::string AgentEngine::machineHash() const
{
    return m_trust->machineHash();
}

PackageRunner* AgentEngine::packageWork() const
{
    return m_parts->packages ? m_parts->packages->runner() : nullptr;
}

const PackageRunner* AgentEngine::packageRunner() const
{
    return packageWork();
}

VmRunner* AgentEngine::vmWork() const
{
    return m_parts->vms ? m_parts->vms->runner() : nullptr;
}

const VmRunner* AgentEngine::vmRunner() const
{
    return vmWork();
}

const BootServer* AgentEngine::bootServer() const
{
    return m_parts->netboot ? m_parts->netboot->server() : nullptr;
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

base::Json AgentEngine::schedules() const
{
    base::Json list = base::Json::Array{};

    for (const auto& c :
         m_parts->tasks ? m_parts->tasks->book().coming(m_voice.now()) : std::vector<fleet::TaskBook::Coming>())
    {
        base::Json one = base::Json().set("id", c.id).set("name", c.name);

        if (c.next)
        {
            one.set("next", base::Time::toIso(*c.next));
        }

        list.push(std::move(one));
    }

    return list;
}

std::string AgentEngine::installModeFor(const std::string& product) const
{
    return m_releases->installMode(product);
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

WorkAnswer AgentEngine::controlWork(fleet::JobControl::Op op, const std::string& commandId,
                                    std::optional<base::TimePoint> until)
{
    return m_work->control(op, { commandId, 0 }, until);
}

WorkAnswer AgentEngine::controlJob(fleet::JobControl::Op op, int jobId)
{
    return jobId > 0 ? m_work->control(op, { {}, jobId }) : WorkAnswer{ "no-job" };
}

base::Json AgentEngine::work() const
{
    return m_work->list();
}

AgentAnswers AgentEngine::answers() const
{
    return AgentAnswers({ m_config, m_db, *m_policy, *m_releases, *m_installs, m_link->identity(), *m_source });
}

base::Json AgentEngine::status() const
{
    return answers().status(
        { m_paused, deferralReason(), m_parts->restarts ? m_parts->restarts->view() : base::Json() });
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
