#include "updraft/agent/AgentEngine.h"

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
#include "commands/AccountCommand.h"
#include "commands/CollectCommand.h"
#include "commands/FetchCommand.h"
#include "commands/MessageCommand.h"
#include "commands/NetbootCommand.h"
#include "commands/PackagesCommand.h"
#include "commands/RestartCommand.h"
#include "commands/ScriptCommand.h"
#include "commands/VmCommand.h"
#include "commands/WakeCommand.h"
#include "CommandSide.h"
#include "fleet/CommandInbox.h"
#include "fleet/CommandResults.h"
#include "fleet/FleetLink.h"
#include "fleet/MachineState.h"
#include "fleet/NearbyDesk.h"
#include "fleet/SettingsRounds.h"
#include "fleet/SystemDesk.h"
#include "InstallGrants.h"
#include "InstallSide.h"
#include "Lookup.h"
#include "PolicySide.h"
#include "ReleaseSide.h"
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
#include "start/ScriptStart.h"
#include "start/SelfServiceStart.h"
#include "start/SessionStart.h"
#include "start/StartRepair.h"
#include "start/TaskStart.h"
#include "start/TelemetryStart.h"
#include "start/VmStart.h"
#include "StateDbReportStore.h"
#include "updraft/agent/AgentIo.h"
#include "updraft/agent/Enrollment.h"
#include "updraft/agent/GeneralCommands.h"
#include "updraft/agent/InstallCommands.h"
#include "updraft/agent/JobCommand.h"
#include "updraft/agent/MachineCopy.h"
#include "updraft/agent/NearbyPass.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/agent/ScriptThread.h"
#include "updraft/agent/SessionCommands.h"
#include "updraft/agent/SoftwareIcons.h"
#include "updraft/agent/SoftwareOffers.h"
#include "updraft/agent/SoftwarePortal.h"
#include "updraft/agent/SystemLimits.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_install/CachedFile.h"
#include "updraft/agent_install/HoldRule.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/agent_install/InstallJob.h"
#include "updraft/agent_install/InstallSpec.h"
#include "updraft/agent_install/OwnUpdate.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/agent_install/SelfUpdate.h"
#include "updraft/agent_run/CommandReports.h"
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/agent_run/OpenPrograms.h"
#include "updraft/agent_sessions/LiveSessions.h"
#include "updraft/agent_work/NetbootDesk.h"
#include "updraft/agent_work/PackageDesk.h"
#include "updraft/agent_work/VmDesk.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Error.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Os.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Result.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/machine_care/FilePart.h"
#include "updraft/machine_care/ManagedSystem.h"
#include "updraft/machine_care/ServicePart.h"
#include "updraft/machine_care/StoredValues.h"
#include "updraft/machine_care/SystemParts.h"
#include "updraft/machine_care/SystemServices.h"
#include "updraft/machine_facts/ComputerProbe.h"
#include "updraft/machine_facts/TelemetryCollector.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/InstallGate.h"
#include "updraft/model/InstallPermit.h"
#include "updraft/model/Policy.h"
#include "updraft/model/PolicyTarget.h"
#include "updraft/model/RootChain.h"
#include "updraft/os_packages/PackageManagers.h"
#include "updraft/settings/OwnSettings.h"
#include "updraft/terminal/Pty.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/StateJournalSink.h"
#include "work/CollectWork.h"
#include "work/FetchWork.h"
#include "work/InstallJobWork.h"
#include "work/PackagesWork.h"
#include "work/QueuedFetchWork.h"
#include "work/QueuedInstallWork.h"
#include "work/QueuedPackagesWork.h"
#include "work/RestartWork.h"
#include "work/ScriptWork.h"
#include "work/TaskWork.h"
#include "work/VmWork.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

namespace
{

using Version = base::Version;

}

AgentEngine::AgentEngine(AgentConfig config, AgentIo io)
    : m_config(std::move(config)),
      m_sharedHttp(io.http),
      m_scheduler(std::make_unique<io::ScopedScheduler>(io.scheduler)),
      m_reactor(io.reactor),
      m_http(std::make_unique<io::ScopedHttpClient>(io.http)),
      m_client(m_config.github, *m_http),
      m_voice(m_config, m_db),
      m_timer(*m_scheduler),
      m_selfUpdate(std::make_unique<SelfUpdate>(m_config, m_db, *m_scheduler, static_cast<SelfUpdate::Host&>(*this))),
      m_openTimer(*m_scheduler),
      m_metered(std::move(io.metered)),
      m_relay(std::move(io.relay)),
      m_machine(std::move(io.machine))
{
    makeCatalogue();
    makeLink();
    makeSettings();
    makeSoftware();
    makeInbox();
    m_grants = std::make_unique<InstallGrants>(m_config, m_voice, m_catalogue, m_software->products());
    m_fetches = FetchStart::make(*m_context, *m_http);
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
    makeWorkControl();
    makeCommandDesk();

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

// In the order they are asked for a command's id, and shown. Each looks for the part it is about when it is asked: some
// come and go with the settings.
void AgentEngine::makeWorkControl()
{
    const auto tell = [this](const std::string& command, const std::string& code)
    {
        if (!m_config.report.url.empty())
        {
            m_results->tell(command, "applied", code);
            m_link->flushSoon();
        }
    };

    const auto cancelled = [this](const std::string& command)
    {
        m_results->tell(command, "failed", "cancelled");
        m_link->flushSoon();
        m_voice.changed();
    };

    m_work = std::make_unique<WorkControl>(m_voice, *m_scheduler, tell);

    WorkControl& control = *m_work;

    control.add(std::make_unique<ScriptWork>(m_scripts));
    control.add(std::make_unique<FetchWork>(control, m_fetches));
    control.add(std::make_unique<QueuedFetchWork>(control, m_fetches));
    control.add(std::make_unique<QueuedInstallWork>(control, m_installs, cancelled));
    control.add(std::make_unique<InstallJobWork>(m_installs));
    control.add(std::make_unique<PackagesWork>(m_packages));
    control.add(std::make_unique<QueuedPackagesWork>(control, m_packages));
    control.add(std::make_unique<VmWork>(m_vms));
    control.add(std::make_unique<CollectWork>(m_bundles));
    control.add(std::make_unique<RestartWork>(m_restarts));
    control.add(std::make_unique<TaskWork>(m_tasks));
}

// The one table of what this agent obeys. Commands come here only from handleCommand, which has them checked.
void AgentEngine::makeCommandDesk()
{
    m_commandSide = std::make_unique<CommandSide>(*this);
    m_commands.add(std::make_shared<GeneralCommands>(*m_commandSide));
    m_commands.add(std::make_shared<InstallCommands>(*m_commandSide));
    m_commands.add(std::make_shared<JobCommand>(*m_work));
    m_commands.add(std::make_shared<ScriptCommand>(m_scripts, m_tasks));
    m_commands.add(std::make_shared<FetchCommand>(m_fetches));
    m_commands.add(std::make_shared<NetbootCommand>(m_netboot));
    m_commands.add(std::make_shared<PackagesCommand>(m_packages));
    m_commands.add(std::make_shared<VmCommand>(m_vms));
    m_commands.add(std::make_shared<SessionCommands>(m_sessions));
    m_commands.add(std::make_shared<RestartCommand>(m_restarts));
    m_commands.add(std::make_shared<CollectCommand>(m_bundles, m_voice));
    m_commands.add(std::make_shared<WakeCommand>(m_wakeSender, m_voice));
    m_commands.add(std::make_shared<MessageCommand>(m_messages));
    m_commands.add(std::make_shared<AccountCommand>(m_config, m_adminTerms, m_voice));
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
    m_software = std::make_unique<SoftwareDesk>(SoftwareContext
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
        m_packages,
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
            m_reports->trust(); // only then: what is queued here goes out at once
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
            m_told,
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
            m_told
        },
        std::move(host));
    m_state = std::make_unique<MachineState>(MachineState::Around
    {
        m_config,
        m_db,
        *m_link,
        *m_trust,
        *m_settings,
        m_relay,
        m_inbox,
        m_catalogue,
        m_policy,
        m_releases,
        m_sessions,
        m_self,
        m_adminTerms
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
    m_system = std::make_unique<SystemDesk>(
        SystemDesk::Around
        {
            m_config,
            m_voice,
            *m_scheduler,
            *m_link,
            *m_settings,
            m_reports,
            m_machine
        });

    const auto idle = [this]
    {
        return !busy() && !(m_sessions && m_sessions->active()) && m_work->inTheWay().empty();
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

    if (m_self)
    {
        m_self->advised(answer);
    }

    if (m_sessions)
    {
        m_sessions->take(answer["tickets"]);
    }

    m_link->renew(answer["certificate"]);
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
    return m_config.deferOnMetered && m_metered && m_metered();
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

void AgentEngine::setSystemKeeper(SystemRunner::Make make)
{
    m_system->setMake(std::move(make));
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
    m_netboot.reset();
    m_packages.reset();
    m_vms.reset();
    m_reports.reset();
    m_system->end();
    m_self.reset();
    m_adminTerms.reset();
    m_accountKeeper.reset();
    m_sessions.reset();
    m_bundles.reset();
    m_scripts.reset();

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

    m_reports = TelemetryStart::make(
        *m_context, { *m_trust, *m_system, *m_software, m_catalogue, m_packages, m_vms },
        { m_postureCollect, m_diskCollect, m_accountSystem }); // before anything that has something to tell
    m_told = ReportStart::make(*m_context);
    m_scripts = ScriptStart::make(*m_context);
    StartRepair(m_config, m_db, m_voice).interruptedJobs();
    m_software->choices().dropUnfinished();
    m_started = true;
    rememberBadVersions();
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

void AgentEngine::rememberBadVersions()
{
    for (const ProductConfig& configured : m_config.products)
    {
        const std::string bad = m_db.setting("self.bad." + configured.name);
        if (configured.self && !bad.empty())
        {
            m_installs->noteFailure(configured.name, bad); // an automatic self-rollback is not retried on its own
        }
    }
}

void AgentEngine::startParts()
{
    m_selfUpdate->resume();
    m_software->products().refresh();
    m_fetches->resume();
    NetbootStart::start(*m_context, m_netboot, m_reactor, m_vms);
    m_nearby->begin();
    PackageStart::start(*m_context, m_packages, m_packageDirs, *m_software, m_catalogue, m_policy, m_releases);
    VmStart::start(*m_context, m_vms, m_reports);
    SessionStart::start(*m_context, m_sessions, *m_trust, m_relay, m_machine);
    RestartStart::start(*m_context, m_restarts, m_restarter);
    TaskStart::start(*m_context, m_tasks, *m_trust, m_scripts);
    MessageStart::start(*m_context, m_messages);
    startPersonal();
    m_system->begin();
    BundleStart::start(*m_context, m_bundles, m_vms);

    if (m_config.wakeSend)
    {
        m_wakeSender = std::make_unique<WakeSender>(*m_scheduler, m_wakeTo);
    }

    m_link->join();
    m_link->listen();
}

// Its accounts, and what whoever sits at it may do.
void AgentEngine::startPersonal()
{
    const auto termsChanged = [this]
    {
        m_reports->accountsChanged();
        m_state->reportTerms();

        if (m_self)
        {
            m_self->rights().changed();
        }
    };

    m_accountKeeper = AccountStart::makeKeeper(*m_context, m_accountSystem, m_reports);
    m_adminTerms = AccountStart::makeTerms(*m_context, m_accountKeeper, termsChanged);
    SelfServiceStart::start(*m_context, m_self,
                            {
                                m_restarts, m_adminTerms, m_accountSystem, m_machine, m_diskCollect,
                                m_mayChangeAccounts.value_or(PackageRunner::isRoot())
                            });
}

// The machine as a whole: when something of it changed.
void AgentEngine::reportState()
{
    m_reports->all();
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

void AgentEngine::selfUpdateLog(const std::string& level, const std::string& product, const std::string& message)
{
    record(level, product, message);
}

void AgentEngine::selfUpdateEvent(const std::string& name, const base::Json& params)
{
    emitEvent(name, params);
}

void AgentEngine::selfUpdateBadVersion(const std::string& product, const std::string& version)
{
    if (version.empty())
    {
        m_installs->forgetFailure(product);
    }
    else
    {
        m_installs->noteFailure(product, version);
    }
}

void AgentEngine::selfUpdateSettled()
{
    m_voice.changed();

    if (m_software->window().due())
    {
        m_openTimer.start(m_software->window().checkEvery()); // it closed for the version that runs now
    }

    if (m_started)
    {
        m_installs->pump();
    }

    if (std::exchange(m_checkWhenSettled, false))
    {
        checkNow();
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

    if (PackageProducts* products = m_packages ? m_packages->products() : nullptr)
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
    return installFor(Chosen::By::Person, product, version, err);
}

bool AgentEngine::installFor(Chosen::By by, const std::string& product, const std::string& version, std::string* err,
                             const std::string& command)
{
    const auto rec = m_db.product(product);
    const auto target = Version::parse(version);

    if (!target)
    {
        if (err)
        {
            *err = "'" + version + "' is not a valid version";
        }

        return false;
    }

    if (const std::string why = m_installs->check().recalled(product, *target); !why.empty())
    {
        if (err)
        {
            *err = why;
        }

        return false;
    }

    if (m_installs->removing(product))
    {
        if (err)
        {
            *err = product + " is being removed";
        }

        return false;
    }

    if (const std::string why =
            m_software->products().find(product) ? std::string() : m_software->choices().choose(product, by);
        !why.empty())
    {
        if (err)
        {
            *err = why == "no-product" ? "unknown product '" + product + "'" : product + " cannot be installed: " + why;
        }

        return false;
    }

    m_installs->forgetFailure(product); // an explicit request overrides the failure back-off
    m_db.setSetting("self.bad." + product, {});

    std::string kind = "install";

    if (rec && !rec->installedVersion.empty())
    {
        const auto cur = Version::parse(rec->installedVersion);

        kind = cur && *target < *cur ? "rollback" : "update";
    }

    InstallSpec spec;
    spec.product = product;
    spec.version = target->toString();
    spec.kind = kind;
    spec.logId = command;

    return enqueue(spec, err);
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

bool AgentEngine::stillWanted(const InstallSpec& spec) const
{
    if (!spec.undoes.empty())
    {
        return m_software->products().installed(spec.product) == spec.undoes;
    }

    if (!spec.automatic || !spec.prestage.empty() || spec.kind == "uninstall")
    {
        return true; // what is fetched ahead isn't installed yet
    }

    const auto policy = m_policy->stored();
    const ProductConfig* pc = m_software->products().find(spec.product);

    if (!policy || !pc)
    {
        return false;
    }

    return !m_releases->kindNow(*policy, *pc, spec.version).empty();
}

std::string AgentEngine::machineHash() const
{
    return m_trust->machineHash();
}

PackageRunner* AgentEngine::packageWork() const
{
    return m_packages ? m_packages->runner() : nullptr;
}

const PackageRunner* AgentEngine::packageRunner() const
{
    return packageWork();
}

VmRunner* AgentEngine::vmWork() const
{
    return m_vms ? m_vms->runner() : nullptr;
}

const VmRunner* AgentEngine::vmRunner() const
{
    return vmWork();
}

const BootServer* AgentEngine::bootServer() const
{
    return m_netboot ? m_netboot->server() : nullptr;
}

DeskBroker* AgentEngine::deskBroker()
{
    return m_sessions ? m_sessions->desk() : nullptr;
}

base::Json AgentEngine::schedules() const
{
    base::Json list = base::Json::Array{};

    for (const auto& c : m_tasks ? m_tasks->book().coming(m_voice.now()) : std::vector<fleet::TaskBook::Coming>())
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
    return answers().status({ m_paused, deferralReason(), m_restarts ? m_restarts->view() : base::Json() });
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
