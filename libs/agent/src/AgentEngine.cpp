#include "updraft/agent/AgentEngine.h"

#include "EngineCommands.h"
#include "InstallSide.h"
#include "Lookup.h"
#include "StateDbReportStore.h"
#include "updraft/agent/AgentIo.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/Enrolment.h"
#include "updraft/agent/MachineCopy.h"
#include "updraft/agent/NearbyPass.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/agent/ScriptThread.h"
#include "updraft/agent/SystemLimits.h"
#include "updraft/agent_install/CachedFile.h"
#include "updraft/agent_install/HoldRule.h"
#include "updraft/agent_install/InstallDesk.h"
#include "updraft/agent_install/OwnUpdate.h"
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
#include "updraft/machine_care/FilePart.h"
#include "updraft/machine_care/ManagedSystem.h"
#include "updraft/machine_care/ServicePart.h"
#include "updraft/machine_care/StoredValues.h"
#include "updraft/machine_care/SystemParts.h"
#include "updraft/machine_care/SystemServices.h"
#include "updraft/machine_facts/ComputerProbe.h"
#include "updraft/machine_facts/TelemetryCollector.h"
#include "updraft/model/InstallGate.h"
#include "updraft/model/InstallPermit.h"
#include "updraft/model/PolicyTarget.h"
#include "updraft/model/RootChain.h"
#include "updraft/os_packages/PackageManagers.h"
#include "updraft/settings/OwnSettings.h"
#include "updraft/terminal/Pty.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/StateJournalSink.h"

#include <algorithm>
#include <filesystem>
#include <set>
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
      m_timer(*m_scheduler),
      m_selfUpdate(std::make_unique<SelfUpdate>(m_config, m_db, *m_scheduler, static_cast<SelfUpdate::Host&>(*this))),
      m_dueTimer(*m_scheduler),
      m_settingsTimer(*m_scheduler),
      m_openTimer(*m_scheduler),
      m_pauseTimer(*m_scheduler),
      m_metered(std::move(io.metered)),
      m_relay(std::move(io.relay)),
      m_machine(std::move(io.machine))
{
    makeCatalogue();
    makeMembership();
    m_outbox = makeOutbox();
    m_fetches = makeFetches();
    makeSource();
    connectTimers();
    m_installSide = std::make_unique<InstallSide>(*this);
    m_installs = std::make_unique<InstallDesk>(m_config, m_db, *m_http, *m_scheduler, *m_installSide);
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

void AgentEngine::makeMembership()
{
    m_intake = std::make_unique<CommandIntake>(m_db, m_config, *m_trust);
    m_identity = std::make_unique<MachineIdentity>(m_config.stateDir);
    m_joining = std::make_unique<Joining>(*m_identity, std::make_unique<io::ScopedHttpClient>(m_sharedHttp),
                                          m_config.report.url, m_config.github.userAgent);

    const auto recordSettings = [this](const std::string& level, const std::string& message)
    {
        record(level, {}, message);
    };

    m_settings = std::make_unique<CentralSettings>(m_config, recordSettings);

    const auto onSettingsDue = [this]
    {
        settingsRound();
    };

    m_settingsTimer.setCallback(onSettingsDue);
}

void AgentEngine::makeSource()
{
    m_home = std::make_unique<HomeUpdates>(m_config, m_db, *m_http);

    m_source = m_config.source.kind == "https"
                   ? ReleaseSource::staticHost(m_config.source.url, m_config.source.authorization, *m_http,
                                               m_config.github.userAgent)
                   : ReleaseSource::gitHub(m_client, m_config.policyRepo, m_config.policyRef);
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

    const auto onWorkDue = [this]
    {
        reevaluate();
        armDueTimer();
    };

    m_dueTimer.setCallback(onWorkDue);

    const auto onOpenAppsDue = [this]
    {
        watchOpenApps();
    };

    m_openTimer.setCallback(onOpenAppsDue);
    m_pauseTimer.setRepeating(true);

    const auto onPauseDue = [this]
    {
        expirePauses();
    };

    m_pauseTimer.setCallback(onPauseDue);
}

AgentEngine::~AgentEngine()
{
    m_nearbyServer.reset();
    m_netboot.reset();
    m_packages.reset();
    m_vms.reset();
    m_reports.reset();
    m_system.reset();
    m_self.reset();
    m_adminTerms.reset();
    m_accountKeeper.reset();
    m_sessions.reset();
    m_bundles.reset();
    m_scripts.reset();

    m_installs.reset(); // stops the running job and waits for it
}

const ProductConfig* AgentEngine::productConfig(const std::string& name) const
{
    for (const ProductConfig& p : m_config.products)
    {
        if (p.name == name)
        {
            return &p;
        }
    }

    if (m_own && m_own->name == name)
    {
        return &*m_own;
    }

    if (const auto part = m_parts.find(name); part != m_parts.end())
    {
        return &part->second;
    }

    const Chosen::Entry* entry = m_chosen->find(name);

    return entry && entry->product.package.empty() ? &entry->product : nullptr;
}

std::string AgentEngine::cachePath(const std::string& product, const std::string& version) const
{
    return m_installs->cache().path(product, version);
}

void AgentEngine::log(const std::string& level, const std::string& product, const std::string& message)
{
    if (m_config.log.keeps(level))
    {
        m_db.addEvent(level, product, message);
    }

    said(level, product, message);
}

void AgentEngine::record(const std::string& level, const std::string& product, const std::string& message)
{
    m_db.addEvent(level, product, message);
    said(level, product, message);
}

void AgentEngine::said(const std::string& level, const std::string& product, const std::string& message)
{
    emitEvent("log", base::Json().set("level", level).set("product", product).set("message", message));

    if (m_installs)
    {
        m_installs->alsoInLog(level, product, message);
    }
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

    addProductRecords();
    checkIdentity();

    if (!restoreAccepted(err))
    {
        return false;
    }

    startReports(); // before anything that has something to tell
    makeCommandReports();
    makeScripts();
    recoverInterrupted();
    dropUnfinishedChoices();
    m_started = true;
    rememberBadVersions();
    startParts();
    m_timer.start(std::chrono::milliseconds(m_config.startupDelayMs));
    armDueTimer(); // something may have been waiting for a time when the agent last stopped
    m_openTimer.start(m_openAppInterval);

    if (m_settings->onTrial())
    {
        m_settingsTimer.start(m_settingsEvery);
    }

    return true;
}

void AgentEngine::startReports()
{
    MachineReports::Host host;

    host.queue = [this](const base::Json& report)
    {
        queueRecord(report);
    };

    host.machine = [this]
    {
        return machineHash();
    };

    host.trust = [this]
    {
        return m_trust->report();
    };

    host.facts = [this](TelemetryCollector::Inputs* in)
    {
        telemetryFacts(in);
    };

    host.systemStates = [this]
    {
        return m_system && m_system->last() ? std::optional(m_system->last()->states) : std::nullopt;
    };

    m_reports =
        std::make_unique<MachineReports>(m_config, m_db, *m_scheduler, std::move(host),
                                         MachineReports::Collect
                                         {
                                             m_postureCollect,
                                             m_diskCollect,
                                             m_accountSystem
                                         });
}

void AgentEngine::telemetryFacts(TelemetryCollector::Inputs* in)
{
    if (m_config.report.posture && OsUpdates::here() == OsUpdates::Os::Windows)
    {
        (packageWork() ? packageWork()->holds() : UpdateHolds()).addFacts(&in->posture);
    }

    for (const auto& [name, id] : m_catalogue->systemNames(systemManager(), m_now()))
    {
        in->packages.push_back(name);
    }

    if (vmWork())
    {
        in->vms = vmWork()->owned();
        in->otherVms = vmWork()->others();
        vmWork()->look(); // for the next report
    }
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

void AgentEngine::addProductRecords()
{
    for (const ProductConfig& configured : m_config.products)
    {
        if (m_db.product(configured.name))
        {
            continue;
        }

        ProductRecord record;
        record.name = configured.name;
        record.channel = configured.channel;
        record.installDir = configured.installDir;

        m_db.upsertProduct(record);
    }
}

// Who this machine is, and whose signatures it goes by.
void AgentEngine::checkIdentity()
{
    MachineCopy::remember(m_config, MachineCopy::hardware());

    if (MachineCopy::hasOldWork(m_config.stateDir))
    {
        dropOriginalsWork();
    }

    if (std::string why; !m_identity->load(&why))
    {
        log("error", {}, why); // it goes on without its server, and says so
    }

    m_trust->load(); // before anything that needs the machine's id

    if (!m_identity->belongsTo(machineHash()))
    {
        log("error", {},
            "this machine's key was made for another machine id: it has to join the fleet again (updraftd enrol)");
    }
}

bool AgentEngine::restoreAccepted(std::string* err)
{
    if (!m_policySerials.restore(m_db.readSetting("policy.accepted").value_or("unreadable")))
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
    refreshOwn();
    m_fetches->resume();
    startBootServer();
    startNearby();
    startPackageRunner();
    startVmRunner();
    startSessions();
    startRestartKeeper();
    startTaskRunner();
    startMessageKeeper();
    startAccountKeeper();
    startSelfService();
    startSystemKeeper();
    startBundleRunner();

    if (m_config.wakeSend)
    {
        m_wakeSender = std::make_unique<WakeSender>(*m_scheduler, m_wakeTo);
    }

    joinFleet();
    startWakeLine();
}

// This machine is a copy of a VM. What the original's fleet had asked it to do is the original's, and so are the
// reports it had not sent. An installation that was cut short is not: its files were copied too, so it is recovered
// here. The numbers of the commands it has seen stay as well, so that the copy does not run once more what the original
// ran before.
void AgentEngine::dropOriginalsWork()
{
    for (const char* key :
         {
             "fetch.queue", "fetch.active", "netboot.plan", "packages.queue", "restart.plan", "scripts.tasks",
             "messages.waiting", "collect.running", "vms.running", "self_service.advice", "self_service.requests",
             "software.report.sig", "state.report.sig", "terms.report.sig", "trust.report.sig", "wake.report.sig"
         })
    {
        m_db.setSetting(key, {});
    }

    std::vector<std::int64_t> ids;

    for (const auto& [id, body] : m_db.pendingReports(m_db.pendingReportCount()))
    {
        ids.push_back(id);
    }

    if (!m_db.dropReports(ids))
    {
        return; // once more at the next start
    }

    MachineCopy::oldWorkGone(m_config.stateDir);
    log("warn", {},
        "this virtual machine is a copy of another: it is a new machine and has to join its fleet by itself (updraftd enrol)");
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

int AgentEngine::addEventListener(EventListener l)
{
    m_eventListeners.emplace(m_nextListener, std::move(l));
    return m_nextListener++;
}

int AgentEngine::addIdleListener(std::function<void()> l)
{
    m_idleListeners.emplace(m_nextListener, std::move(l));
    return m_nextListener++;
}

void AgentEngine::removeListener(int id)
{
    m_eventListeners.erase(id);
    m_idleListeners.erase(id);
}

// A copy: a listener may add or remove listeners while it runs.
void AgentEngine::emitEvent(const std::string& name, const base::Json& params)
{
    const auto listeners = m_eventListeners;
    for (const auto& [id, l] : listeners)
    {
        l(name, params);
    }
}

void AgentEngine::notifyIdle()
{
    const auto listeners = m_idleListeners;
    for (const auto& [id, l] : listeners)
    {
        l();
    }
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
    emitEvent("stateChanged", status());

    if (!m_db.setting("window.back").empty())
    {
        m_openTimer.start(openAppInterval()); // it closed for the version that runs now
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

void AgentEngine::recoverInterrupted()
{
    for (const JobRecord& j : m_db.jobsInState("running"))
    {
        if (j.kind == "uninstall")
        {
            const bool gone = !m_db.product(j.product); // it was final, and only the job's last line is missing
            const Removal::Result result =
                gone ? Removal::Result{ true, false, {}, {} } : Removal::recover(m_db, j, m_config.stateDir);

            m_db.updateJob(j.id,
                           gone                ? "succeeded"
                           : result.rolledBack ? "rolledback"
                                               : "failed",
                           "recovered", 0, result.error);
            record(gone ? "info" : "warn", j.product, gone ? "it was removed" : "removing it was " + result.error);
            continue;
        }

        const std::string backup = uds::Journal::backupDirFor(m_config.stateDir, j.id);
        const uds::RollbackReport rep = uds::recoverJob(&m_db, j.id, backup);

        m_db.updateJob(j.id, rep.ok ? "rolledback" : "failed", "recovered", 0,
                       rep.ok ? "interrupted by a restart; changes were rolled back"
                              : base::Text::join(rep.warnings, "; "));

        if (rep.ok)
        {
            m_db.clearJournal(j.id);
            base::Fs::removeTree(backup);
        }

        record(
            rep.ok ? "warn" : "error", j.product,
            "job " + std::to_string(j.id) + " (" + j.fromVer + " -> " + j.toVer + ") was interrupted; " +
                (rep.ok ? std::string("rolled back") : "rollback incomplete: " + base::Text::join(rep.warnings, ";")));
    }
}

void AgentEngine::setPaused(bool p)
{
    m_paused = p;
    emitEvent("stateChanged", status());
}

void AgentEngine::checkNow()
{
    if (m_selfUpdate->holding())
    {
        m_checkWhenSettled = true; // the other parts of Updraft would otherwise wait a whole interval for their update
        return;
    }

    if (m_checking || !m_started)
    {
        return;
    }

    m_checking = true;
    m_consoleLacks.reset();
    m_checkAgain = false;
    m_checkBegan = std::chrono::steady_clock::now();
    m_nothingYet = false;
    m_lastCheckError.clear();
    emitEvent("checkStarted", base::Json::Object{});

    const auto then = [this]
    {
        const auto thenFetchPolicy = [this]
        {
            fetchPolicy();
        };

        fetchCatalogue(thenFetchPolicy);
    };

    if (!m_home->wantsLook(m_now(), false))
    {
        return fetchTrust(then);
    }

    const auto looked = [this, then](bool)
    {
        fetchTrust(then);
    };

    lookWithoutToken(looked);
}

void AgentEngine::lookWithoutToken(std::function<void(bool open)> then)
{
    const auto looked = [this, then = std::move(then)](bool open)
    {
        if (open)
        {
            m_config.github.token.clear();
            m_client.dropToken();

            const std::string why = m_home->dropToken();

            record(why.empty() ? "info" : "warn", {},
                   why.empty() ? "Updraft's repository is public: the token for it is gone from the settings"
                               : "Updraft's repository is public, but its token is still in the settings: " + why);
        }

        then(open);
    };

    m_home->look(m_now(), looked);
}

// Before the policy, and on its own: a policy that did not change says nothing about who may sign the next one. Goes on
// whatever comes of it: without a trust file nothing is accepted, and with an older one the machine works on.
void AgentEngine::fetchTrust(std::function<void()> then)
{
    const std::string path = TrustFile::beside(m_config.policyPath);

    auto callback = [this, path, then = std::move(then)](base::Result<FetchedFile> f)
    {
        if (!f && HomeUpdates::refusedToken(f.error()) && m_home->wantsLook(m_now(), true))
        {
            const auto looked = [this, then](bool open)
            {
                open ? fetchTrust(then) : then();
            };

            return lookWithoutToken(looked);
        }

        if (!f)
        {
            log("warn", {}, "no trust file from the update source: " + m_home->said(f.error()));
        }

        if (!f || f->notModified)
        {
            return then();
        }

        auto onTrustSignature = [this, file = *f, then](base::Result<FetchedFile> sig)
        {
            if (sig)
            {
                return takeTrust(file, sig->bytes, then);
            }

            log("warn", {}, "no signature of the trust file: " + sig.error().message);
            then();
        };

        m_source->fetchPolicyFile(path + ".sig", {}, std::move(onTrustSignature));
    };

    m_source->fetchPolicyFile(path, m_trust->etag(), std::move(callback));
}

// roots.json is only asked for when the trust file is of a root this machine does not know.
void AgentEngine::takeTrust(const FetchedFile& file, const std::string& sig, std::function<void()> then)
{
    const auto taken = [this, file, sig, then](const std::string& roots)
    {
        if (m_trust->take(file.bytes, sig, roots) && m_trust->report()["problem"].isNull())
        {
            m_trust->setEtag(file.etag);
        }

        shareWithFleet();
        then();
    };

    if (m_trust->trust().rootSigned(file.bytes, sig))
    {
        return taken({});
    }

    auto callback = [taken](base::Result<FetchedFile> roots)
    {
        taken(roots ? roots->bytes : std::string());
    };

    m_source->fetchPolicyFile(RootChain::beside(m_config.policyPath), {}, std::move(callback));
}

void AgentEngine::fetchPolicy()
{
    const std::string etag = storedPolicy() ? m_db.setting("policy.etag") : std::string();

    const auto callback = [this](base::Result<FetchedFile> doc)
    {
        onPolicyFetched(std::move(doc));
    };

    m_source->fetchPolicyFile(m_config.policyPath, etag, callback);
}

void AgentEngine::finishCheck()
{
    if (std::exchange(m_checkAgain, false))
    {
        const auto path = [this]
        {
            checkNow();
        };

        m_scheduler->post(path);
    }

    maybeQueueState(); // after a check that failed, too: a fleet with nothing published yet still sees its machines
    flushReports();    // anything queued while the server was unreachable
    m_checking = false;
    m_lastCheck = base::Time::now();
    settleLateInstalls();
    emitEvent("checkFinished", base::Json::Object{});
    emitEvent("stateChanged", status());
    m_installs->pump();

    if (!busy())
    {
        notifyIdle();
    }
}

void AgentEngine::failCheck(const std::string& level, const std::string& message)
{
    m_lastCheckError = message;
    log(level, {}, message);
    finishCheck();
}

// The last one accepted, as long as whoever signed it may still sign one.
std::optional<Policy> AgentEngine::storedPolicy() const
{
    if (!m_policySerials.lastCounts(m_trust->trust(), machineHash()))
    {
        return std::nullopt;
    }

    const std::string text =
        m_db.currentPolicyJson(); // another one than was accepted last: stopped before it was stored

    return m_policySerials.isLast(base::Crypto::sha256Hex(text)) ? Policy::fromJson(text) : std::nullopt;
}

void AgentEngine::useStoredPolicy()
{
    if (const auto stored = storedPolicy())
    {
        if (const std::string why = stored->refusal(m_config.minPolicySerial, m_now()); !why.empty())
        {
            failCheck("error", why);
            return;
        }

        applyPolicy(*stored);
    }

    finishCheck();
}

// The fleet's own server says that it has no policy, and this machine never had one: a new fleet, not a fault. One that
// was there and is gone is a fault, and so is an address elsewhere, which may be mistyped.
bool AgentEngine::awaitsFirstPolicy(const base::Error& e) const
{
    return e.kind == base::Error::Kind::NotFound && !m_db.currentPolicySerial() && fleetHasUpdates();
}

bool AgentEngine::fleetHasUpdates() const
{
    const std::string& report = m_config.report.url;

    return report.ends_with("/v1/report") &&
           m_config.source.url.starts_with(report.substr(0, report.rfind("/v1/report") + 1));
}

void AgentEngine::onPolicyFetched(base::Result<FetchedFile> doc)
{
    if (!doc.ok() && awaitsFirstPolicy(doc.error()))
    {
        m_nothingYet = true;
        finishCheck();
        return;
    }

    if (!doc.ok())
    {
        m_lastCheckError = m_home->said(doc.error());
        log("warn", {}, "policy check failed: " + m_lastCheckError);
        finishCheck();
        return;
    }

    if (doc->notModified)
    {
        useStoredPolicy();
        return;
    }

    std::string bytes = std::move(doc->bytes);
    std::string etag = std::move(doc->etag);

    auto callback = [this, bytes, etag](base::Result<FetchedFile> sig)
    {
        if (!sig.ok())
        {
            failCheck("error", "policy signature unavailable: " + sig.error().message);
            return;
        }

        acceptPolicy(bytes, sig->bytes, etag);
    };

    m_source->fetchPolicyFile(m_config.policyPath + ".sig", {}, std::move(callback));
}

// The signature is checked over the raw bytes before they are parsed; a policy that fails never replaces the last good
// one.
void AgentEngine::acceptPolicy(const std::string& bytes, const std::string& sig, const std::string& etag)
{
    std::string signer;

    const std::string bad = m_trust->trust().verifyPolicy(bytes, sig, machineHash(), m_now(), &signer);
    if (!bad.empty())
    {
        failCheck("error", "policy refused: " + bad);
        return;
    }

    std::string perr;
    const auto policy = Policy::fromJson(bytes, &perr);

    if (!policy)
    {
        failCheck("error", "policy is invalid: " + perr);
        return;
    }

    if (const std::string why = policy->refusal(m_config.minPolicySerial, m_now()); !why.empty())
    {
        const auto stored = storedPolicy();
        if (!stored || !stored->refusal(m_config.minPolicySerial, m_now()).empty())
        {
            failCheck("error", why);
            return;
        }

        m_lastCheckError = why;
        log("error", {}, why);
        useStoredPolicy();
        return;
    }

    storeAndApply(*policy, bytes, etag, signer);
}

void AgentEngine::storeAndApply(const Policy& policy, const std::string& bytes, const std::string& etag,
                                const std::string& signer)
{
    const std::string name = "Policy " + std::to_string(policy.serial);

    const auto save = [this](std::string* why)
    {
        const bool saved = m_db.setSetting("policy.accepted", m_policySerials.toJson());

        if (!saved)
        {
            *why = m_db.lastError();
        }

        return saved;
    };

    if (const std::string why = m_policySerials.admit({ name, policy.serial, base::Crypto::sha256Hex(bytes), signer },
                                                      m_trust->trust(), machineHash(), save);
        !why.empty())
    {
        m_lastCheckError = why;
        log("error", {}, why);
        return useStoredPolicy();
    }

    // the serial is known first: stopped in between, the same policy is stored at the next check
    const bool changed = m_db.currentPolicyJson() != bytes;

    if (changed && !m_db.storePolicy(policy.serial, bytes, etag))
    {
        m_lastCheckError = "cannot store the policy: " + m_db.lastError();
        finishCheck();
        return;
    }

    m_db.setSetting("policy.etag", etag);

    if (changed)
    {
        log("info", {}, name + " accepted, approved by " + signer);
        emitEvent("policyUpdated", base::Json().set("serial", double(policy.serial)));
    }

    applyPolicy(policy);
    finishCheck();
}

std::string AgentEngine::deferralReason() const
{
    if (m_paused)
    {
        return "paused";
    }

    if (!m_config.maintenanceWindow.contains(m_now()))
    {
        return "outside the maintenance window";
    }

    if (m_config.deferOnMetered && m_metered && m_metered())
    {
        return "metered connection";
    }

    return {};
}

bool AgentEngine::downloadsBlocked() const
{
    return m_paused || (m_config.deferOnMetered && m_metered && m_metered());
}

base::TimePoint AgentEngine::publisherNext(const std::string& product, base::TimePoint now) const
{
    return Lookup::value(m_targetInfo, product).nextAllowed(now);
}

AgentEngine::Gate AgentEngine::installGate(const std::string& product, const PendingRelease& p) const
{
    const ProductConfig* pc = productConfig(product);
    const base::TimePoint now = m_now();
    const PolicyTarget ti = Lookup::value(m_targetInfo, product);
    InstallGate::Inputs in;
    in.now = now;
    in.publisherNext = publisherNext(product, now);
    in.automatic = installModeFor(product) == "auto";
    in.approved = p.flag("approved");
    in.since = p.time("since");
    in.floor = ti.floor;
    in.forceAfterHours = ti.forceAfterHours;
    in.chosen = p.time("when");
    in.schedule = pc && !pc->installSchedule.empty() ? &pc->installSchedule : &m_config.installSchedule;
    in.window = &m_config.maintenanceWindow;

    return InstallGate::decide(in);
}

// The held release's reason or time changed (a schedule passed, the rollout reached this machine): remember it and tell
// the UI.
void AgentEngine::updatePendingGate(const std::string& product, PendingRelease p, const Gate& g)
{
    const std::string oldReason = p.reason();
    const std::string oldAt = p.text("installAt");
    const std::string at = g.until ? StoredValues::localTimeText(*g.until) : std::string();

    if (oldReason == g.reason && oldAt == at)
    {
        return;
    }

    p.set("reason", g.reason);

    if (at.empty())
    {
        p.erase("installAt");
    }
    else
    {
        p.set("installAt", at);
    }

    setPending(product, p);

    ProductRecord rec = m_db.productOrNew(product);
    rec.state = g.reason == "approval" ? "awaiting-approval" : "ready";

    m_db.upsertProduct(rec);

    if (g.reason == "approval" && oldReason != "approval")
    {
        // a package fetched ahead of time just became this machine's target and now asks: this is the moment to tell
        // the user
        base::Json ev = p.json();

        ev.set("product", product).set("notify", installModeFor(product) == "ask");
        emitEvent("approvalNeeded", ev);
    }

    emitEvent("stateChanged", status());
}

void AgentEngine::armDueTimer()
{
    m_dueTimer.stop();

    if (!m_started)
    {
        return;
    }

    std::optional<base::TimePoint> next;

    for (const ProductConfig& pc : allProducts())
    {
        const auto at = pending(pc.name).time("installAt");
        if (at && (!next || *at < *next))
        {
            next = at;
        }
    }

    if (!next)
    {
        return;
    }

    // a little late rather than a little early (a timer that fires just before the time would find nothing to do);
    // at most 6 hours ahead, so a clock change or a sleep never leaves it far off: it is recomputed on every wake
    const std::int64_t ms = std::clamp<std::int64_t>((*next - m_now()).count() + 1000, 1000, 6 * 3600 * 1000);

    m_dueTimer.start(std::chrono::milliseconds(ms));
}

// Looks for an application that kept its update waiting and is closed now.
void AgentEngine::watchOpenApps()
{
    const auto waiting = [this](const ProductConfig& pc)
    {
        return pending(pc.name).reason() == "in-use";
    };

    const auto closed = [&](const ProductConfig& pc)
    {
        return waiting(pc) && !OpenPrograms::under(pending(pc.name).text("app"));
    };

    const std::vector<ProductConfig> all = allProducts();

    if (!busy() && !downloadsBlocked() && std::ranges::any_of(all, closed))
    {
        reevaluate();
    }

    bringWindowBack();

    if (std::ranges::any_of(all, waiting) || !m_db.setting("window.back").empty())
    {
        m_openTimer.start(openAppInterval());
    }
}

void AgentEngine::reevaluate()
{
    if (!m_started || m_checking || m_selfUpdate->holding())
    {
        return;
    }

    const auto stored = storedPolicy();
    if (stored && stored->refusal(m_config.minPolicySerial, m_now()).empty())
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

    refreshOwn(); // a grant ends by itself

    for (const ProductConfig& pc : allProducts())
    {
        if (m_installs->removing(pc.name))
        {
            continue;
        }

        if (!managed(pc.name) && !m_catalogue->grant(pc.name, m_now()))
        {
            // it stays as it is, and gets nothing new
            m_lastResolution.erase(pc.name);
            m_targetInfo.erase(pc.name);
            releaseUnwanted(pc.name, {});
            continue;
        }

        const ResolveContext ctx = resolveContext(pc);
        const Resolution res = resolved(policy, ctx);

        m_lastResolution[pc.name] = res;

        if (res.action == Resolution::Action::Blocked)
        {
            log("warn", pc.name, "blocked: " + res.reason);
        }

        const PolicyTarget ti = PolicyTarget::of(policy, ctx, res); // when this product may install

        m_targetInfo[pc.name] = ti;

        std::set<std::string> wanted; // versions that may keep waiting for this machine

        const bool enqueued = scheduleTarget(pc, res, ti, deferral, blocked, wanted);
        if (!pc.self)
        {
            scheduleFetchAhead(
                pc, PolicyTarget::fetchAhead(policy, ctx, res, Lookup::value(m_installs->failures(), pc.name)), blocked,
                enqueued, wanted);
        }

        releaseUnwanted(pc.name, wanted);
    }

    if (PackageProducts* products = m_packages ? m_packages->products() : nullptr)
    {
        products->setProducts(systemProducts());

        const auto fleet = [this](const ProductConfig& pc)
        {
            return resolveContext(pc);
        };

        products->apply(policy, fleet, { deferral, m_now(), m_config.checkIntervalMinutes });
    }

    followAssigned();
    armDueTimer();
    maybeQueueState();
}

ResolveContext AgentEngine::resolveContext(const ProductConfig& pc) const
{
    const auto rec = m_db.product(pc.name);
    ResolveContext ctx;
    ctx.product = pc.name;
    ctx.channel = rec && !rec->channel.empty() ? rec->channel : pc.channel;
    ctx.platform = m_config.platform;
    ctx.machineId = m_config.machineId;

    ctx.hostGroups.insert(ctx.hostGroups.end(), m_config.hostGroups.begin(), m_config.hostGroups.end());

    if (!m_config.own.empty())
    {
        ctx.ownGroups = ResolveContext::groupsIn(m_config.own);
    }

    if (rec && !rec->installedVersion.empty())
    {
        ctx.installed = base::Version::parse(rec->installedVersion);
    }

    return ctx;
}

Resolution AgentEngine::resolved(const Policy& policy, const ResolveContext& ctx) const
{
    const auto had = ctx.installed ? ctx.installed : Version::parse(m_db.setting(Removal::hadKey(ctx.product)));

    return goingBack(policy).check(policy.resolve(ctx), ctx, had);
}

std::string AgentEngine::jobKind(const Resolution& res)
{
    if (!res.target)
    {
        return {};
    }

    switch (res.action)
    {
    case Resolution::Action::Install:
        return "install";
    case Resolution::Action::Upgrade:
        return "update";
    case Resolution::Action::Downgrade:
        return "rollback";
    default:
        return {};
    }
}

// The policy's target for this machine: queue it, or keep it waiting. Returns whether a job was queued.
bool AgentEngine::scheduleTarget(const ProductConfig& pc, const Resolution& res, const PolicyTarget& ti,
                                 const std::string& deferral, bool blocked, std::set<std::string>& wanted)
{
    const std::string& name = pc.name;
    const std::string kind = jobKind(res);
    const std::string target = res.target ? res.target->toString() : std::string();

    // refused for its signature alone: another trust file may vouch for it
    m_installs->retryWithNewTrust(name);

    if (kind.empty() || Lookup::value(m_installs->failures(), name) == target)
    {
        return false; // failed before: wait for a manual action or a new target
    }

    std::string err;

    if (pc.self ||
        kind == "rollback") // the agent's own package and moves off a recalled version are never held, only deferred
    {
        return deferral.empty() && enqueue(InstallSpec
        {
            name,
            target,
            kind,
            true
        }, &err);
    }

    wanted.insert(target);

    if (blocked || m_db.setting("skip." + name) == target)
    {
        return false;
    }

    InstallSpec spec
    {
        name,
        target,
        kind,
        true
    };

    spec.forceAfterHours = ti.forceAfterHours;

    if (!releaseHeld(name, target, ti, spec))
    {
        return false;
    }

    return enqueue(spec, &err);
}

// The target is already downloaded (fetched ahead of time, or waiting): false while something still holds it.
bool AgentEngine::releaseHeld(const std::string& product, const std::string& v, const PolicyTarget& ti,
                              InstallSpec& spec)
{
    PendingRelease release = pending(product);

    if (release.version() != v)
    {
        return true;
    }

    if (HoldRule::fetchedAhead(release.reason()))
    {
        release.setTime("since", m_now()); // the grace period starts when it can first be installed here
        release.set("reason", std::string());
    }

    if (release.reason() == "attended")
    {
        return false; // waits for the user; nothing to retry
    }

    if (release.reason() == "in-use")
    {
        if (OpenPrograms::under(release.text("app")))
        {
            return false;
        }

        if (release.text("when") == "now")
        {
            return spec.approved = true; // somebody asked for it: no window to wait for
        }
    }

    const Gate gate = installGate(product, release);
    if (!gate.reason.empty())
    {
        updatePendingGate(product, release, gate);
        return false;
    }

    if (!release.flag("approved") && installModeFor(product) != "auto")
    {
        record("info", product,
               "installing " + v + " without approval: the publisher requires it after " +
                   std::to_string(ti.forceAfterHours) + " hours");
    }

    spec.approved = true; // released: nothing holds it any more
    return true;
}

// Fetch ahead of time: a version that is not (yet) this machine's target.
void AgentEngine::scheduleFetchAhead(const ProductConfig& pc, const std::optional<PolicyTarget::Ahead>& pre,
                                     bool blocked, bool enqueued, std::set<std::string>& wanted)
{
    const std::string& name = pc.name;

    if (!pre)
    {
        return;
    }

    const std::string pv = pre->version.toString();
    const std::string& why = pre->why;

    wanted.insert(pv);

    PendingRelease release = pending(name);
    const std::string pr = release.reason();

    if (release.version() == pv)
    {
        if (pr != why && HoldRule::fetchedAhead(pr))
        {
            release.set("reason", why);
            setPending(name, release);
        }

        return;
    }

    if (blocked || enqueued || m_installs->has(name) || m_db.setting("skip." + name) == pv)
    {
        return;
    }

    if (!release.empty() && !HoldRule::fetchedAhead(pr))
    {
        return;
    }

    InstallSpec spec
    {
        name,
        pv,
        "update",
        true
    };

    spec.prestage = why;

    std::string err;

    enqueue(spec, &err);
}

// Something held for a version this machine no longer wants (recalled, retargeted, skipped): let it go.
void AgentEngine::releaseUnwanted(const std::string& product, const std::set<std::string>& wanted)
{
    const PendingRelease release = pending(product);
    if (release.empty() || wanted.contains(release.version()))
    {
        return;
    }

    setPending(product, {});

    ProductRecord record = m_db.productOrNew(product);

    if (record.state == "awaiting-approval" || record.state == "ready")
    {
        record.state = "idle";
    }

    m_db.upsertProduct(record);
    m_installs->prune(product);
    emitEvent("stateChanged", status());
}

bool AgentEngine::install(const std::string& product, const std::string& version, std::string* err)
{
    return installFor(m_commandLogId.empty() ? Chosen::By::Person : Chosen::By::Fleet, product, version, err);
}

bool AgentEngine::installFor(Chosen::By by, const std::string& product, const std::string& version, std::string* err)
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

    if (const std::string why = productConfig(product) ? std::string() : choose(product, by); !why.empty())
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

    return enqueue({ product, target->toString(), kind, false }, err);
}

bool AgentEngine::rollback(const std::string& product, const std::string& version, std::string* err)
{
    return m_installs->rollback(product, version, m_commandLogId, err);
}

bool AgentEngine::cancel(int jobId)
{
    return m_installs->cancel(jobId);
}

bool AgentEngine::enqueue(InstallSpec spec, std::string* err)
{
    if (spec.logId.empty())
    {
        spec.logId = m_commandLogId;
    }

    return m_installs->enqueue(spec, err);
}

bool AgentEngine::busy() const
{
    return m_installs->busy() || m_checking;
}

void AgentEngine::idleWhenDone()
{
    if (!busy())
    {
        notifyIdle();
    }
}

void AgentEngine::dropLeases(const InstallHost::Ended& end)
{
    m_pauseUntil.erase(leaseKey({ end.spec.logId, 0 }));
    m_pauseUntil.erase(leaseKey({ {}, end.job }));
}

void AgentEngine::onJobEnded(const InstallHost::Ended& end)
{
    const std::string& product = end.spec.product;

    dropLeases(end);

    if (!end.ok)
    {
        forgetFailedChoice(product);
    }

    if (end.ok)
    {
        m_softwareFailed.erase(product);
    }
    else if (end.state == "failed" || end.state == "rolledback")
    {
        softwareFailed(product, end.spec.kind == "uninstall" ? "remove" : "install");
    }

    softwareChanged();
    emitEvent("stateChanged", status());

    // A successful install may free this machine to fetch what was announced for later (the next version, the target
    // it was outside the rollout for). Only an automatic install looks again: a manual one or a rollback is the user's
    // or the health check's decision, and failures never loop.
    m_installs->dropUnwanted();

    if (end.ok && end.spec.automatic && end.spec.kind != "rollback" && end.spec.prestage.empty() &&
        m_installs->queue().empty())
    {
        reevaluate();
    }

    maybeQueueState();
    m_installs->pump();
    idleWhenDone();
}

void AgentEngine::onJobHeld(const std::string& reason)
{
    armDueTimer();

    if (reason == "in-use")
    {
        bringWindowBack();
        m_openTimer.start(openAppInterval());
    }

    maybeQueueState();
    emitEvent("stateChanged", status());
    m_installs->pump();
    idleWhenDone();
}

void AgentEngine::onRemoved(const InstallHost::Ended& end)
{
    dropLeases(end);
    m_chosen->forget(end.spec.product);
    softwareChanged();
    emitEvent("stateChanged", status());
    maybeQueueState();
    m_installs->pump();
    idleWhenDone();
}

void AgentEngine::onHandedOff(const std::string& product)
{
    emitEvent("stateChanged", status());
    requestRestart(product);
    idleWhenDone();
}

bool AgentEngine::stillWanted(const InstallSpec& spec) const
{
    if (!spec.undoes.empty())
    {
        return installedOf(spec.product) == spec.undoes;
    }

    if (!spec.automatic || !spec.prestage.empty() || spec.kind == "uninstall")
    {
        return true; // what is fetched ahead isn't installed yet
    }

    const auto policy = storedPolicy();
    const ProductConfig* pc = productConfig(spec.product);

    if (!policy || !pc)
    {
        return false;
    }

    const Resolution resolution = resolved(*policy, resolveContext(*pc));

    return !jobKind(resolution).empty() && resolution.target->toString() == spec.version;
}

void AgentEngine::startNearby()
{
    if (!m_config.nearby.from.empty())
    {
        const auto authorize = [this](const std::string& path)
        {
            const auto resources = [this](std::string_view text)
            {
                return m_identity->sign(DocumentKind::Nearby, text);
            };

            return NearbyPass::header(m_identity->certificate(), path, base::Time::now(), resources);
        };

        m_installs->askNearby(m_config.nearby.from, authorize);
    }

    if (!m_config.nearby.serve)
    {
        return;
    }

    const auto logNearby = [this](const std::string& level, const std::string& line)
    {
        log(level, {}, line);
    };

    m_nearbyServer = std::make_unique<NearbyServer>(*m_scheduler, m_config.nearby, logNearby);
    shareWithFleet();
    m_nearbyServer->start(m_installs->cache().files());
}

void AgentEngine::shareWithFleet()
{
    if (m_nearbyServer && m_trust->trust().file())
    {
        m_nearbyServer->believe(*m_trust->trust().file());
    }
}

// "" = this release may go on. A person signed that in the package's grant: a manifest alone never makes the agent run
// a vendor's code, unless external_installers.without_grant says so for agent.json's products. Those need no grant for
// an Updraft package, and going back to one that was here before is always possible.
std::string AgentEngine::grantRefusal(const std::string& product, const Artifact& art, bool rollback) const
{
    const ProductConfig* pc = productConfig(product);
    if (art.external() && pc && pc->self)
    {
        return "the updater cannot update itself with a vendor installer";
    }

    const auto no = InstallPermit::refusal(permitFacts(product, art, rollback));

    return no ? product + ": " + no->why : std::string();
}

InstallPermit::Facts AgentEngine::permitFacts(const std::string& product, const Artifact& art, bool rollback) const
{
    InstallPermit::Facts facts
    {
        art,
        m_config.externalInstallers.enabled,
        !managed(product) && !rollback,
        {},
        {},
        Lookup::value(m_acceptedLicenses, product),
        {}
    };

    facts.grant = m_catalogue->grant(product, m_now(), &facts.missing);
    facts.optional = m_config.externalInstallers.withoutGrant && managed(product);
    facts.withdrawn = facts.optional && m_catalogue->withdrawn(product, m_now());

    // ASCII on both sides: the manifest's URL is ASCII, and the hosts list keeps an international name as "xn--..."
    if (const auto url = base::Url::parse(art.url))
    {
        facts.server = url->host();
    }

    return facts;
}

// One record per finished job. Only what a fleet view needs: no user names, paths, host names or IP addresses, and
// no error text (it can contain paths), only the phase that failed. The machine is a hash of the root's key and the
// machine id, so two fleets cannot match up their machines.
void AgentEngine::queueReport(const InstallJob& j, const std::string& outcome, const std::string& error)
{
    if (m_config.report.url.empty())
    {
        return;
    }

    const std::string code = ReportFacts::errorCode(error);
    const auto rec = m_db.product(j.spec.product);
    const ProductConfig* pc = productConfig(j.spec.product);
    base::Json json;

    json.set("machine", machineHash())
        .set("platform", m_config.platform)
        .set("agent", OwnUpdate::running().toString())
        .set("product", j.spec.product)
        .set("from", j.from)
        .set("version", j.spec.version)
        .set("channel", rec && !rec->channel.empty() ? rec->channel : (pc ? pc->channel : std::string()))
        .set("kind", j.spec.kind)
        .set("automatic", j.spec.automatic)
        .set("outcome", outcome)
        .set("rollback", j.spec.kind == "rollback" || outcome == "rolledback")
        .set("ts", StoredValues::timeText(base::Time::now()));

    if (!code.empty())
    {
        json.set("error_code", code);
    }

    queueRecord(json);
}

std::string AgentEngine::machineHash() const
{
    return m_trust->machineHash();
}

SystemReport::States AgentEngine::systemStates() const
{
    const bool kept = m_system && m_system->wished().apply != SystemItems::Apply::Off && m_system->last();

    return kept ? m_system->last()->states : SystemReport::States{};
}

// A snapshot of this machine, not an event: per product what is installed and what is downloaded and waiting (and until
// when). It is only sent when it differs from the last one, or after a day. Same privacy rules as job reports; the host
// groups are the admin's own labels for rings and are what lets a fleet view roll machines up.
void AgentEngine::maybeQueueState()
{
    m_reports->all();
    queueAdminTerms();
    maybeQueueSoftware();

    if (m_config.report.url.empty() || !m_config.report.state)
    {
        return;
    }

    base::Json products = base::Json::Array{};

    for (const ProductConfig& pc : allProducts())
    {
        products.push(stateOf(pc));
    }

    base::Json json;

    json.set("type", "state")
        .set("machine", machineHash())
        .set("platform", m_config.platform)
        .set("agent", OwnUpdate::running().toString())
        .set("products", std::move(products));

    if (!m_config.hostGroups.empty())
    {
        base::Json groups = base::Json::Array{};

        for (const std::string& g : m_config.hostGroups)
        {
            groups.push(g);
        }

        json.set("host_groups", std::move(groups));
    }

    TelemetryCollector::addName(m_config, &json);

    if (m_config.report.details)
    {
        json.set("computer", ComputerProbe::read().toJson());
    }

    const std::string sig = base::Crypto::sha256Hex(json.dump());
    const base::TimePoint now = base::Time::now();

    const auto last = StoredValues::time(m_db.setting("state.report.ts"));
    if (sig == m_db.setting("state.report.sig") && last && now - *last < std::chrono::hours(24))
    {
        return;
    }

    json.set("ts", StoredValues::timeText(now));
    m_db.setSetting("state.report.sig", sig);
    m_db.setSetting("state.report.ts", StoredValues::timeText(now));
    queueRecord(json);
}

// One product in the state report: what is installed, and what is downloaded and waiting (and until when).
base::Json AgentEngine::stateOf(const ProductConfig& pc) const
{
    const auto rec = m_db.product(pc.name);
    base::Json json;

    json.set("product", pc.name)
        .set("installed", rec ? rec->installedVersion : std::string())
        .set("channel", rec && !rec->channel.empty() ? rec->channel : pc.channel)
        .set("install_mode", installModeFor(pc.name));

    if (m_db.setting("delivery." + pc.name) == "vendor")
    {
        json.set("delivery", "vendor"); // installed by the vendor's own installer
    }

    if (const PendingRelease release = pending(pc.name); !release.empty())
    {
        json.set("ready", release.version())
            .set("ready_reason", release.member("reason").isString() ? release.reason() : std::string("approval"));

        if (release.has("installAt"))
        {
            json.set("install_at", release.member("installAt"));
        }
    }

    return json;
}

void AgentEngine::queueCommandResult(const std::string& commandId, const std::string& outcome, const std::string& code,
                                     const fleet::ApprovedBy& by)
{
    base::Json json;

    json.set("type", "command_result")
        .set("machine", machineHash())
        .set("command", commandId)
        .set("outcome", outcome)
        .set("code", code);

    if (!by.approvers.empty())
    {
        // fingerprints only: each console has the trust file with the names
        base::Json keys = base::Json::Array{};

        for (const fleet::Approver& s : by.approvers)
        {
            keys.push(s.fingerprint);
        }

        json.set("signers", std::move(keys));
    }

    // nothing more will follow (a script's final result and an install's log end the command's output themselves)
    if (code != "started" && code != "queued" && code != "paused" && !streamsInstallLog(commandId))
    {
        json.set("final", true);
    }

    m_outbox->queue(json.dump());
}

bool AgentEngine::streamsInstallLog(const std::string& commandId) const
{
    if (const InstallJob* job = m_installs->job(); job && job->spec.logId == commandId)
    {
        return job->logStream != nullptr;
    }

    if (!m_config.report.installLogs || m_config.report.url.empty())
    {
        return false;
    }

    const auto hasLogId = [&](const InstallSpec& s)
    {
        return s.logId == commandId;
    };

    return std::ranges::any_of(m_installs->queue(), hasLogId);
}

std::string AgentEngine::fetchRefusal(const fleet::Fetch& fetch) const
{
    return m_fetches->refusal(fetch);
}

bool AgentEngine::startFetch(const fleet::Command& command)
{
    if (!m_fetches->refusal(command.fetch).empty())
    {
        return false;
    }

    m_fetches->start(command.id, command.fetch);
    return true;
}

std::string AgentEngine::scriptRefusal(const fleet::Script& script) const
{
    return m_scripts->refusal(script);
}

bool AgentEngine::startScript(const fleet::Command& command)
{
    return m_scripts->start(command, m_commandApprovedBy);
}

std::string AgentEngine::packagesRefusal(const fleet::Packages& packages) const
{
    return m_packages->refusal(packages);
}

bool AgentEngine::startPackages(const fleet::Command& command)
{
    return m_packages->start(command);
}

std::string AgentEngine::vmsRefusal(const fleet::Vms& vms) const
{
    return m_vms->refusal(vms);
}

bool AgentEngine::startVms(const fleet::Command& command)
{
    return m_vms->start(command);
}

std::string AgentEngine::netbootRefusal(const fleet::Netboot& netboot) const
{
    return m_netboot->refusal(netboot);
}

bool AgentEngine::startNetboot(const fleet::Command& command)
{
    return m_netboot->start(command);
}

std::string AgentEngine::startDesk(const fleet::Command& command, const std::string& envelope)
{
    return m_sessions->startDesk(command, envelope, m_commandApprovedBy);
}

std::string AgentEngine::startTerminal(const fleet::Command& command)
{
    return m_sessions->startTerminal(command, m_commandApprovedBy);
}

std::string AgentEngine::startManage(const fleet::Command& command)
{
    return m_sessions->startManage(command, m_commandApprovedBy);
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

bool AgentEngine::packagesWait(const std::string& commandId) const
{
    return packageWork() && packageWork()->waits(commandId);
}

void AgentEngine::makeCommandReports()
{
    CommandReports::Host host;

    host.machine = [this]
    {
        return machineHash();
    };

    host.queue = [this](const base::Json& report)
    {
        queueRecord(report);
    };

    host.record = [this](const std::string& level, const std::string& text)
    {
        record(level, {}, text);
    };

    host.log = [this](const std::string& level, const std::string& text)
    {
        log(level, {}, text);
    };

    m_told = std::make_unique<CommandReports>(*m_identity, std::move(host));
}

void AgentEngine::makeScripts()
{
    ScriptThread::Host host;

    host.changed = [this](const std::string& command, bool paused)
    {
        onScriptPaused(command, paused);
    };

    host.ended = [this](const std::string& command)
    {
        m_pauseUntil.erase(command);
    };

    host.record = [this](const std::string& level, const std::string& text)
    {
        record(level, {}, text);
    };

    m_scripts = std::make_unique<ScriptThread>(m_config, *m_scheduler, *m_told, std::move(host));
}

void AgentEngine::startVmRunner()
{
    VmDesk::Host host;

    host.changed = [this]
    {
        m_db.setSetting("telemetry.report.ts", {}); // telemetry goes with the next report
        m_reports->telemetry();
    };

    host.record = [this](const std::string& level, const std::string& text)
    {
        record(level, {}, text);
    };

    m_vms = std::make_unique<VmDesk>(m_config, m_db, *m_scheduler, *m_told, std::move(host));
    m_vms->begin();
}

void AgentEngine::startBootServer()
{
    NetbootDesk::Host host;

    host.network = [this](const boot_net::BootNetwork& network)
    {
        static_cast<boot_net::BootNetwork&>(m_config.netboot) = network;

        if (m_vms)
        {
            m_vms->bootChanged();
        }
    };

    host.record = [this](const std::string& level, const std::string& text)
    {
        record(level, {}, text);
    };

    host.log = [this](const std::string& level, const std::string& text)
    {
        log(level, {}, text);
    };

    m_netboot = std::make_unique<NetbootDesk>(m_config, m_db, *m_scheduler, m_reactor, *m_told, std::move(host));
    m_netboot->begin();
}

void AgentEngine::startPackageRunner()
{
    PackageDesk::Host host;

    host.granted = [this](const std::string& name)
    {
        return m_catalogue->systemNames(systemManager(), m_now()).contains(name);
    };

    host.products = [this]
    {
        return systemProducts();
    };

    host.changed = [this](const fleet::Packages& packages, const PackageJob::Result& result)
    {
        systemChanged(packages, result);
    };

    host.installed = [this](const std::string& product, const std::string& version)
    {
        return systemInstalled(product, version);
    };

    host.mayGoBack = [this](const ProductConfig& product, const std::string& had, const std::string& to,
                            const GoingBack::Older& older)
    {
        const auto policy = storedPolicy();

        return policy && goingBack(*policy).allowed(resolveContext(product), had, to, older);
    };

    host.record = [this](const std::string& level, const std::string& product, const std::string& text)
    {
        record(level, product, text);
    };

    host.log = [this](const std::string& level, const std::string& text)
    {
        log(level, {}, text);
    };

    m_packages = std::make_unique<PackageDesk>(m_config, m_db, *m_scheduler, *m_told, m_packageDirs, std::move(host));
    m_packages->begin();
}

void AgentEngine::startSessions()
{
    LiveSessions::Host host;

    host.machine = [this]
    {
        return machineHash();
    };

    host.trust = [this](const fleet::ApprovedBy& by)
    {
        return m_trust->trustFor(by);
    };

    host.twoPeople = [this]
    {
        return wantsTwoPeople();
    };

    host.able = [this]
    {
        m_outbox->flushFresh();
    };

    host.event = [this](const std::string& name, const base::Json& params)
    {
        emitEvent(name, params);
    };

    host.record = [this](const std::string& level, const std::string& text)
    {
        record(level, {}, text);
    };

    host.log = [this](const std::string& level, const std::string& text)
    {
        log(level, {}, text);
    };

    m_sessions = std::make_unique<LiveSessions>(m_config, *m_identity, *m_scheduler, *m_told, m_relay, m_machine,
                                                std::move(host));
    m_sessions->begin();
}

std::unique_ptr<FetchDesk> AgentEngine::makeFetches()
{
    FetchDesk::Host host;

    host.chunk = [this](const std::string& command, const ScriptChunk& chunk)
    {
        m_told->output(command, chunk);
    };

    host.started = [this](const std::string& command)
    {
        queueCommandResult(command, "applied", "started");
    };

    host.ended = [this](const std::string& command, const FileFetcher::Result& result)
    {
        m_pauseUntil.erase(command);
        m_told->endedAs("fetch", command, result.outcome, result.code, result.detail);
    };

    host.record = [this](const std::string& text)
    {
        record("info", {}, text);
    };

    host.log = [this](const std::string& text)
    {
        log("info", {}, text);
    };

    return std::make_unique<FetchDesk>(m_config, m_db, *m_http, *m_scheduler, std::move(host));
}

bool AgentEngine::wantsTwoPeople() const
{
    return m_trust->trust().file() && !m_trust->trust().file()->twoPersonActions.empty();
}

std::string AgentEngine::startRestart(const fleet::Command& command)
{
    if (!m_restarts)
    {
        return "restart-off";
    }

    if (const std::string why = m_restarts->refusal(); !why.empty())
    {
        return why;
    }

    return m_restarts->start(command.id, m_commandApprovedBy.describe()) ? "" : "start";
}

// Work that a restart would leave half done. A download goes on by itself afterwards.
std::string AgentEngine::workInTheWay() const
{
    if (m_installs->job())
    {
        return "an install";
    }

    if (packageWork() && !packageWork()->idle())
    {
        return "the package manager";
    }

    if (m_bundles && !m_bundles->idle())
    {
        return "a file collection";
    }

    if (vmWork() && !vmWork()->idle())
    {
        return "work on a virtual machine";
    }

    return m_scripts && !m_scripts->running().empty() ? "a script" : "";
}

std::string AgentEngine::startCollect(const fleet::Command& command)
{
    if (!m_bundles)
    {
        return "collect-off";
    }

    const std::string why = m_bundles->start(command.id, command.collect, m_commandApprovedBy.keys());

    if (why.empty())
    {
        record("info", {},
               "command " + command.id + ": collecting " + command.collect.describe() + " for " +
                   m_commandApprovedBy.describe());
    }

    return why;
}

std::string AgentEngine::sendWake(const fleet::Command& command)
{
    const std::string why = m_wakeSender ? m_wakeSender->send(command.wake) : "wake-off";

    record(why.empty() ? "info" : "warn", {},
           "command " + command.id + ": wake packets for " + std::to_string(command.wake.macs.size()) +
               " address(es) " + (why.empty() ? "sent" : "not sent (" + why + ")") + ", asked by " +
               m_commandApprovedBy.describe());
    return why;
}

void AgentEngine::startBundleRunner()
{
    const std::string cutOff = m_db.setting("collect.running");
    BundleRunner::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        m_told->output(id, c);
    };

    host.running = [this](const std::string& id)
    {
        m_db.setSetting("collect.running", id);
    };

    host.room = [this]
    {
        return m_outbox->room();
    };

    host.picture = [this](const std::string& vm, VmRunner::Picture* job)
    {
        return vmWork() ? vmWork()->picture(vm, job) : std::string("vms-off");
    };

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        record(outcome == "applied" ? "info" : "warn", {},
               "command " + id + " (collect): " + outcome + (code.empty() ? "" : " (" + code + ")"));
        m_told->ended(id, outcome, code);
    };

    m_bundles = std::make_unique<BundleRunner>(
        *m_scheduler, BundleRunner::Options
        {
            m_config.collect,
            machineHash(),
            m_config.stateDir,
            m_identity.get()
        },
        std::move(host));

    if (!cutOff.empty())
    {
        m_bundles->interrupted(cutOff);
    }

    if (!m_config.collect.enabled && !(m_config.vms.enabled && m_config.vms.pictures))
    {
        m_bundles.reset();
    }
}

void AgentEngine::startRestartKeeper()
{
    const std::string saved = m_db.setting("restart.plan");

    if (!m_config.restart.enabled)
    {
        // turned off since: what was planned ends here
        if (!saved.empty())
        {
            const auto each = [this](const std::string& id)
            {
                m_told->ended(id, "refused", "restart-off");
            };

            RestartKeeper::abandon(saved, each);
        }

        m_db.setSetting("restart.plan", {});
        return;
    }

    RestartKeeper::Host host;

    host.now = [this]
    {
        return m_now();
    };

    host.boot = m_restarter.boot;
    host.restart = m_restarter.restart;

    host.busy = [this]
    {
        return workInTheWay();
    };

    host.line = [this](const std::string& id, std::int64_t seq, const std::string& text)
    {
        record("info", {}, "command " + id + " (restart): " + base::Text::trimmed(text));
        m_told->output(id, { seq, "out", text });
    };

    host.result =
        [this](const std::string& id, const std::string& outcome, const std::string& code, const std::string& detail)
    {
        record(outcome == "applied" ? "info" : "warn", {},
               "command " + id + " (restart): " + outcome + " (" + code + ")" + (detail.empty() ? "" : ": " + detail));
        m_told->ended(id, outcome, code);
    };

    host.save = [this](const std::string& state)
    {
        m_db.setSetting("restart.plan", state);
    };

    host.changed = [this]
    {
        emitEvent("restartChanged", base::Json().set("restart", m_restarts ? m_restarts->view() : base::Json()));
    };

    m_restarts = std::make_unique<RestartKeeper>(*m_scheduler, m_config.restart, m_restarter.root, std::move(host));

    if (!saved.empty())
    {
        m_restarts->resume(saved);
    }
}

std::string AgentEngine::scheduleScript(const fleet::Command& command)
{
    const std::string why = scriptRefusal(command.script);
    if (!why.empty() && why != "busy")
    {
        return why;
    }

    return m_tasks ? m_tasks->add(command, m_commandApprovedBy) : "start";
}

void AgentEngine::startTaskRunner()
{
    TaskRunner::Host host;

    host.now = [this]
    {
        return m_now();
    };

    host.trust = [this]() -> const Trust&
    {
        return m_trust->trust();
    };

    // an owner who takes no commands any more wants no scripts from earlier ones either
    host.refusal = [this](const fleet::Script& s)
    {
        return m_config.report.commands ? scriptRefusal(s) : std::string("commands-off");
    };

    host.start = [this](const fleet::Command& run, const fleet::ApprovedBy& by)
    {
        const fleet::ApprovedBy current = std::exchange(m_commandApprovedBy, by);
        const bool started = startScript(run);

        m_commandApprovedBy = current;
        return started;
    };

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        queueCommandResult(id, outcome, code);

        const auto path = [this]
        {
            flushReports();
        };

        m_scheduler->post(path);
    };

    host.save = [this](const std::string& state)
    {
        m_db.setSetting("scripts.tasks", state);
        emitEvent("schedulesChanged", base::Json(base::Json::Object{}));
    };

    host.log = [this](const std::string& level, const std::string& message)
    {
        record(level, {}, message);
    };

    m_tasks = std::make_unique<TaskRunner>(*m_scheduler, machineHash(), std::move(host));
    m_tasks->resume(m_db.setting("scripts.tasks"));
}

base::Json AgentEngine::schedules() const
{
    base::Json list = base::Json::Array{};

    for (const auto& c : m_tasks ? m_tasks->book().coming(m_now()) : std::vector<fleet::TaskBook::Coming>())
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

std::string AgentEngine::takeMessage(const fleet::Command& command)
{
    return m_messages ? m_messages->add(command.id, m_commandApprovedBy.describe(), command.message, command.expires)
                      : "messages-off";
}

std::string AgentEngine::changeAccount(const fleet::Command& command)
{
    if (!m_config.accountsEnabled)
    {
        return "accounts-off";
    }

    const fleet::AccountChange& change = command.localAccount;
    const std::string why =
        change.forATime()
            ? m_adminTerms->give({ change.name, *change.minutes, "command", m_commandApprovedBy.describe(), {} },
                                 command.id)
            : m_adminTerms->change(command.id, change);

    record(why.empty() ? "info" : "warn", {},
           "command " + command.id + ": " + command.localAccount.describe() + ", asked by " +
               m_commandApprovedBy.describe() + (why.empty() ? "" : " (" + why + ")"));
    return why;
}

void AgentEngine::startSelfService()
{
    SelfService::Host host;

    host.setting = [this](const std::string& key)
    {
        return m_db.setting(key);
    };

    host.keep = [this](const std::string& key, const std::string& value)
    {
        m_db.setSetting(key, value);
    };

    host.tell = [this](const std::string& event)
    {
        emitEvent(event, base::Json::Object{});
    };

    host.restartPlanned = [this]
    {
        return m_restarts && !m_restarts->view().isNull();
    };

    host.disks = m_diskCollect;

    host.record = [this](const std::string& level, const std::string& text)
    {
        record(level, {}, text);
    };

    host.machine = m_machine ? m_machine : ManagedSystem::here();

    host.problems = [this]
    {
        return problemsForHelp();
    };

    const auto system = base::Platform::currentOs();
    const bool knows = system == base::Os::MacOS || system == base::Os::Linux ||
                       system == base::Os::Windows; // Haiku has one user, who may do everything

    host.rights.terms = knows ? m_adminTerms.get() : nullptr;
    host.rights.can = m_config.accountsEnabled && m_mayChangeAccounts.value_or(PackageRunner::isRoot());

    host.rights.accounts = [this](const auto& cancelled)
    {
        return m_accountSystem(cancelled)->read();
    };

    if (!m_config.report.url.empty())
    {
        host.help = [this](const HelpRequest& r)
        {
            queueRecord(
                base::Json().set("type", "help_request").set("machine", machineHash()).set("request", r.toJson()));
        };
    }

    m_self = std::make_unique<SelfService>(*m_scheduler, m_config.selfService, std::move(host));

    if (m_config.report.url.empty())
    {
        m_self->alone();
    }
}

// Of Updraft's own history, never of the system's log.
std::vector<HelpRequest::Problem> AgentEngine::problemsForHelp() const
{
    std::vector<HelpRequest::Problem> out;

    for (const EventRecord& e : m_db.recentEvents(2000))
    {
        if (e.level == "info" || e.level == "debug" || !e.ts || e.message.empty())
        {
            continue;
        }

        out.push_back(HelpRequest::problemLine(base::Time::toIso(*e.ts),
                                               (e.product.empty() ? "" : e.product + ": ") + e.message));

        if (out.size() == HelpRequest::kProblems)
        {
            break;
        }
    }

    return out;
}

void AgentEngine::startAccountKeeper()
{
    const std::string kRunning = "accounts.running";

    const auto each = [this](const std::string& id)
    {
        m_told->ended(id, "failed", "interrupted");
    };

    AccountKeeper::abandon(m_db.setting(kRunning), each);
    m_db.setSetting(kRunning, {});

    AccountKeeper::Host host;

    host.save = [this, kRunning](const std::string& ids)
    {
        m_db.setSetting(kRunning, ids);
    };

    host.result = [this](const std::string& id, const AccountSystem::Outcome& o)
    {
        record(o.outcome == "applied" ? "info" : "warn", {},
               "command " + id + " (local-account): " + o.outcome + (o.code.empty() ? "" : " (" + o.code + ")"));
        m_told->ended(id, o.outcome, o.code);

        m_reports->accountsChanged();
    };

    m_accountKeeper = std::make_unique<AccountKeeper>(*m_scheduler, std::move(host), m_accountSystem);

    const std::string kTerms = "accounts.terms";
    AdminTerms::Host terms;

    terms.now = []
    {
        return base::Time::now();
    };

    terms.boot = &BootMark::now;

    terms.accounts = [this]() -> AccountKeeper&
    {
        return *m_accountKeeper;
    };

    terms.save = [this, kTerms](const std::string& state)
    {
        m_db.setSetting(kTerms, state);
    };

    terms.record = [this](const std::string& level, const std::string& text)
    {
        record(level, {}, text);
    };

    terms.changed = [this]
    {
        m_reports->accountsChanged();
        queueAdminTerms();

        if (m_self)
        {
            m_self->rights().changed();
        }
    };

    m_adminTerms = std::make_unique<AdminTerms>(*m_scheduler, std::move(terms), m_db.setting(kTerms));
}

// When it changed and once a day: whoever looks after this machine has to hear of rights that somebody here took
// without asking.
void AgentEngine::queueAdminTerms()
{
    const std::string kSent = "terms.report.ts";
    const std::string kSig = "terms.report.sig";

    if (m_config.report.url.empty() || !m_adminTerms)
    {
        return;
    }

    const auto all = m_adminTerms->all();

    if (all.empty())
    {
        return;
    }

    base::Json terms
    {
        base::Json::Array{}
    };

    for (const AdminTerm& t : all)
    {
        terms.push(t.toJson());
    }

    const base::Json json =
        base::Json().set("type", "admin_terms").set("machine", machineHash()).set("terms", std::move(terms));
    const std::string sig = base::Crypto::sha256Hex(m_config.report.url + json.dump());
    const base::TimePoint now = base::Time::now();

    const auto last = StoredValues::time(m_db.setting(kSent));
    if (sig == m_db.setting(kSig) && last && now >= *last && now - *last < std::chrono::hours(24))
    {
        return;
    }

    m_db.setSetting(kSig, sig);
    m_db.setSetting(kSent, StoredValues::timeText(now));
    queueRecord(json);
}

void AgentEngine::startMessageKeeper()
{
    const std::string saved = m_db.setting("messages.waiting");

    if (!m_config.messagesEnabled)
    {
        // turned off since
        const auto each = [this](const std::string& id)
        {
            m_told->ended(id, "refused", "messages-off");
        };

        MessageKeeper::abandon(saved, each);
        m_db.setSetting("messages.waiting", {});
        return;
    }

    MessageKeeper::Host host;

    host.now = [this]
    {
        return m_now();
    };

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        record("info", {}, "command " + id + " (message): " + code);
        m_told->ended(id, outcome, code);

        const auto path = [this]
        {
            flushReports();
        };

        m_scheduler->post(path);
    };

    host.save = [this](const std::string& state)
    {
        m_db.setSetting("messages.waiting", state);
    };

    host.changed = [this]
    {
        emitEvent("messagesChanged", base::Json::Object());
    };

    m_messages = std::make_unique<MessageKeeper>(*m_scheduler, std::move(host));

    if (!saved.empty())
    {
        m_messages->resume(saved);
    }
}

void AgentEngine::handleCommands(const base::Json& envelopes)
{
    if (!m_intake->readable() && envelopes.size() > 0)
    {
        log("error", {},
            "ignored " + std::to_string(envelopes.size()) +
                " command(s): the last command serial in the state database is unreadable");
        return;
    }

    // Nobody's signature can count yet. They are not refused: the server hands them out again once the trust file is
    // here.
    if (!m_trust->trust().file() && m_trust->trust().problem().empty())
    {
        return;
    }

    for (std::size_t i = 0; i < envelopes.size(); ++i)
    {
        handleCommand(envelopes[i].dump());
    }
}

void AgentEngine::handleCommand(const std::string& envelope)
{
    auto taken = m_intake->take(envelope, base::Time::now());

    if (taken.notForThisMachine)
    {
        return;
    }

    if (!taken.command)
    {
        record("warn", {}, "ignored a command: " + taken.error);

        if (const auto refusal = m_intake->refusal(taken, envelope, base::Time::now()))
        {
            queueRecord(*refusal);
        }

        return;
    }

    std::string why;
    if (const std::string code = m_told->secrecy().open(&*taken.command, &why); !code.empty())
    {
        record("warn", {},
               "command " + taken.command->id + " (run-script): refused (" + code + ")" +
                   (why.empty() ? "" : ": " + why));
        queueCommandResult(taken.command->id, "refused", code, taken.approvedBy);
        flushSoon();
        return;
    }

    EngineCommands target(*this, envelope);
    const auto result = CommandExecutor(target).run(taken);

    record("info", taken.command->product,
           "command " + taken.command->id + " (" + fleet::CommandCodec::actionName(taken.command->action) + ")" +
               " approved by " + taken.approvedBy.describe() + ": " + result.outcome);
    setCommandApprovedBy({});
    queueCommandResult(taken.command->id, result.outcome, result.code, taken.approvedBy);
    flushSoon();
}

void AgentEngine::flushSoon()
{
    const auto flush = [this]
    {
        flushReports();
    };

    m_scheduler->post(flush);
}

// Signed installs of something this machine did not know when they came.
void AgentEngine::settleLateInstalls()
{
    std::vector<LateInstall> now;
    std::vector<LateInstall> later;

    for (LateInstall& l : m_late)
    {
        (std::exchange(l.nextCheck, false) ? later : now).push_back(std::move(l));
    }

    m_late = std::move(later);

    if (!m_late.empty())
    {
        const auto path = [this]
        {
            checkNow();
        };

        m_scheduler->post(path);
    }

    for (const LateInstall& l : now)
    {
        EngineCommands target(*this, {}, false);

        CommandExecutor::Result result
        {
            "refused",
            "expired"
        };

        if (base::Time::now() < l.command.expires)
        {
            result = CommandExecutor(target).run(fleet::VerifiedCommand
            {
                .command = l.command,
                .approvedBy = l.by
            });
        }

        setCommandApprovedBy({});
        record("info", l.command.product,
               "command " + l.command.id + " (install), after a look at the catalogue: " + result.outcome +
                   (result.code.empty() ? "" : " (" + result.code + ")"));
        queueCommandResult(l.command.id, result.outcome, result.code, l.by);

        const auto path = [this]
        {
            flushReports();
        };

        m_scheduler->post(path);
    }
}

// The outbox keeps its records in the state db; commands in the server's answer go through handleCommands.
std::unique_ptr<ReportOutbox> AgentEngine::makeOutbox()
{
    ReportOutbox::Hooks hooks;

    hooks.authorization = [this](const std::string& m, const std::string& u, const std::string& b)
    {
        return m_identity->authorization(m, u, b);
    };

    hooks.refused = [this](const base::Json& answer)
    {
        return serverRefused(answer);
    };

    hooks.taken = [this](const base::Json& answer)
    {
        serverAnswered(answer);
    };

    hooks.fields = [this]
    {
        base::Json fields = commandFields();

        return fields.set("lacks", abilities().toJson()).object();
    };

    hooks.onTrust = [this](const std::string& json, const std::string& sigFile, const std::string& roots)
    {
        const std::int64_t before = m_trust->trust().serial();

        m_trust->take(json, sigFile, roots);
        shareWithFleet();

        if (m_trust->trust().serial() != before)
        {
            m_reports->trust(); // only then: what is queued here goes out at once
        }
    };

    hooks.onCommands = [this](const base::Json& commands)
    {
        if (commands.isArray())
        {
            handleCommands(commands);
        }
    };

    hooks.warn = [this](const std::string& m)
    {
        log("warn", {}, m);
    };

    hooks.settled = [this](bool taken)
    {
        if (m_wake)
        {
            m_wake->reported(taken);
        }
    };

    ReportOutbox::Settings settings
    {
        m_config.report.url,
        m_config.github.userAgent,
        m_config.report.commands
    };

    if (m_config.report.url.empty())
    {
        settings.url.clear();
    }

    return std::make_unique<ReportOutbox>(std::make_unique<StateDbReportStore>(m_db),
                                          std::make_unique<io::ScopedHttpClient>(m_sharedHttp), std::move(settings),
                                          std::move(hooks));
}

// Why the server does not take this machine's requests. Whether to try once more.
bool AgentEngine::serverRefused(const base::Json& answer)
{
    const std::string& code = answer["code"].asString();

    if (const auto next = answer["next"].integer(); code == "behind" && next)
    {
        // this machine was set back to an earlier state
        m_identity->goOnFrom(*next);
        return true;
    }

    if (std::exchange(m_serverRefusal, code) != code)
    {
        log("error", {}, "the fleet server refuses this machine: " + answer["message"].asString());
    }

    return false;
}

SystemKeeper AgentEngine::systemKeeper(const SystemKeeper::Cancelled& cancelled) const
{
    const auto file = SystemRecordFile::at(m_config.stateDir + SystemRecordFile::kName);

    if (m_config.scope != Scope::System)
    {
        return { file, {}, SystemRecordFile::here(), "own-user", cancelled };
    }

    const auto make = m_machine ? m_machine : ManagedSystem::here();
    const auto services = std::make_shared<SystemServices>(make ? make(cancelled) : nullptr);
    std::vector<std::string> own{ m_config.stateDir };

    if (!m_config.file.empty())
    {
        own.push_back(m_config.file);
    }

    std::vector<std::string> ours;

    if (m_config.netboot.enabled)
    {
        ours.push_back("dnsmasq"); // machines start from it
    }

    SystemKeeper::Parts parts = SystemParts::here(cancelled, ours);
    parts[SystemItem::Kind::Service] = std::make_shared<ServicePart>(services);
    parts[SystemItem::Kind::File] = std::make_shared<FilePart>(m_config.stateDir + "/system-kept", own, services);

    return { file, std::move(parts), SystemRecordFile::here(), "not-here", cancelled };
}

void AgentEngine::startSystemKeeper()
{
    // Without anything to keep there may still be something to put back: settings that were on trial and failed.
    if (m_config.systemItems.apply == SystemItems::Apply::Off &&
        !base::Fs::existsAny(m_config.stateDir + SystemRecordFile::kName))
    {
        return;
    }

    std::string ignored;
    const auto locks = SettingsKeeper::locksOf(base::Json::parse(m_config.own).value_or(base::Json()), &ignored);
    SystemKeeper::Wish wish
    {
        m_config.systemItems,
        SystemKeeper::locked(locks),
        m_settings->onTrial()
    };

    m_outbox->setNewConnections(wish.onTrial);

    const auto makeKeeper = [this](const auto& cancelled)
    {
        return systemKeeper(cancelled);
    };

    const auto onSystemLooked = [this]
    {
        systemLooked();
    };

    m_system = std::make_unique<SystemRunner>(*m_scheduler, std::move(wish), m_systemMake ? m_systemMake : makeKeeper,
                                              onSystemLooked);
    m_system->look();
}

void AgentEngine::systemLooked()
{
    for (const auto& c : m_system->last()->changes)
    {
        record(c.what == "failed" ? "warn" : "info", {},
               "operating system: " + c.id + ": " + c.what + (c.why.empty() ? "" : " (" + c.why + ")"));
    }

    for (const auto& c : m_system->last()->changes)
    {
        if (SystemReport::tells(c.what))
        {
            m_reports->happened({ c.id, c.what, c.why });
        }
    }

    m_reports->system();
    emitEvent("systemChanged", base::Json(base::Json::Object{}));

    if (!m_settings->onTrial())
    {
        return;
    }

    m_looked = m_outbox->begun();
    m_outbox->flushFresh();
}

// The server took a report. That proves new settings only once the operating system is as they say, and with an
// exchange that began after that: the answer to an earlier one says nothing about, say, a firewall that is on since.
bool AgentEngine::settingsProven() const
{
    if (!m_system || !m_settings->onTrial())
    {
        return true;
    }

    return m_looked && !m_system->busy() && m_outbox->begun() > *m_looked;
}

void AgentEngine::settingsReached()
{
    if (!m_settings->onTrial())
    {
        return;
    }

    // First that nothing is to be put back any more. The other way round, settings that count could be taken for failed
    // ones.
    if (m_system && !SystemKeeper::confirm(SystemRecordFile::at(m_config.stateDir + SystemRecordFile::kName)))
    {
        return log("error", {}, "cannot write " + m_config.stateDir + SystemRecordFile::kName);
    }

    m_settings->reached();
    m_outbox->setNewConnections(false);

    if (!m_system)
    {
        return;
    }

    m_system->setOnTrial(false);

    if (!m_system->wished().giveBack.empty())
    {
        m_system->look(); // which waits for this
    }
}

// New settings are given half an hour to reach the server. Without it nobody could put them right from there.
void AgentEngine::settingsRound()
{
    constexpr int kRounds = 6;

    if (m_reloadWanted)
    {
        return reloadWhenIdle();
    }

    if (!m_settings->onTrial())
    {
        return;
    }

    m_reloadWanted = ++m_settingsRounds >= kRounds && m_settings->giveUp();

    if (m_reloadWanted)
    {
        return reloadWhenIdle();
    }

    flushReports();
    m_settingsTimer.start(m_settingsEvery);
}

void AgentEngine::reloadWhenIdle()
{
    if (busy() || (m_sessions && m_sessions->active()) || !workInTheWay().empty())
    {
        return m_settingsTimer.start(std::min(m_settingsEvery, std::chrono::milliseconds(15000)));
    }

    m_reloadWanted = false;
    record("info", {}, "the agent starts again with new settings");
    emitEvent("reloadPending", base::Json().set("own", m_ownFileChanged));
}

// The history says which settings, never what they are: one may be a password.
void AgentEngine::ownFileChanged()
{
    std::string why;
    const auto text = base::Fs::readFile(m_config.file, CentralSettings::kMaxOwn, &why);
    const auto now = text ? base::Json::parse(*text, &why) : std::nullopt;

    if (!now)
    {
        return log("error", {}, "the changed settings cannot be read: " + why);
    }

    const auto what = settings::OwnSettings::differences(base::Json::parse(m_config.own).value_or(base::Json()), *now);

    if (what.empty())
    {
        return;
    }

    record("info", {}, "settings changed on this computer: " + base::Text::join(what, ", "));
    m_ownFileChanged = true;

    if (std::exchange(m_reloadWanted, true))
    {
        return;
    }

    const auto path = [this]
    {
        reloadWhenIdle();
    };

    m_scheduler->post(path);
}

void AgentEngine::serverAnswered(const base::Json& answer)
{
    m_serverRefusal.clear();

    const std::string told = m_settings->seen().dump();
    const auto assigned = m_settings->serial(SettingsSchema::Part::Software);

    if (settingsProven())
    {
        settingsReached();
    }

    if (m_self)
    {
        m_self->advised(answer);
    }

    if (m_settings->take(answer["settings"], m_trust->trust(), machineHash(), base::Time::now()))
    {
        if (!std::exchange(m_reloadWanted, true))
        {
            const auto path = [this]
            {
                reloadWhenIdle();
            };

            m_scheduler->post(path);
        }
    }
    else if (m_settings->seen().dump() != told)
    {
        const auto path = [this]
        {
            flushReports();
        };

        m_scheduler->post(path); // they stay, or were refused: the console should not wait hours to hear it
    }

    if (m_settings->serial(SettingsSchema::Part::Software) != assigned)
    {
        softwareChanged();

        const auto path = [this]
        {
            checkNow();
        };

        m_scheduler->post(path); // what is assigned may have been published a moment ago
    }

    std::string why;
    if (answer["certificate"].isString() && !m_identity->keepCertificate(answer["certificate"].asString(), &why))
    {
        log("warn", {}, why);
    }

    if (m_sessions)
    {
        m_sessions->take(answer["tickets"]);
    }

    const auto done = [this](const Joining::Result& r)
    {
        record(r.ok ? "info" : "warn", {},
               r.ok ? "this machine has a new key" : "this machine could not renew its key: " + r.message);
    };

    m_joining->renewIfDue(base::Time::now(), done);
}

// Into the fleet with the code an installer left, or because someone ran `updraftd enrol` meanwhile.
void AgentEngine::joinFleet()
{
    if (m_config.report.url.empty() || m_identity->joined() || m_joining->busy() ||
        std::chrono::steady_clock::now() < m_joinNotBefore)
    {
        return;
    }

    std::string why;

    if (!m_identity->load(&why))
    {
        return log("error", {}, why);
    }

    const std::string file = m_config.stateDir + MachineIdentity::kCodeFile;
    const bool inFile = base::Fs::existsAny(file);

    if (m_identity->joined() || (!inFile && m_config.enrolCode.empty()))
    {
        return;
    }

    const auto code = inFile ? base::Fs::readFile(file, 256, &why) : std::optional(m_config.enrolCode);

    if (!code)
    {
        return log("error", {}, why);
    }

    auto done = [this, file](const Joining::Result& r)
    {
        if (!r.ok)
        {
            m_joinNotBefore = std::chrono::steady_clock::now() + std::chrono::minutes(5);
            return record("warn", {}, "this machine could not join the fleet: " + r.message);
        }

        base::Fs::remove(file);
        record("info", {}, "this machine has joined the fleet");

        const std::string left =
            m_config.enrolCode.empty() || m_config.file.empty() ? std::string() : Enrolment::dropCode(m_config.file);
        if (!left.empty())
        {
            log("warn", {}, "the enrolment code is still in " + m_config.file + ": " + left);
        }

        m_config.enrolCode.clear();
        startWakeLine();
        flushReports();
    };

    m_joining->join(*code, machineHash(), std::move(done));
}

// With report.live: the server says at once when a command waits, and the usual report fetches it.
void AgentEngine::startWakeLine()
{
    if (!m_config.report.live || !m_identity->joined() || m_wake)
    {
        return;
    }

    WakeLine::Hooks hooks;

    hooks.fields = [this]
    {
        return commandFields();
    };

    hooks.allowed = [this]
    {
        return !(m_config.deferOnMetered && m_metered && m_metered());
    };

    hooks.wake = [this](std::optional<WakeLine::Clock::time_point> check)
    {
        hinted(check);
    };

    const auto authorizeRequest = [this](const std::string& m, const std::string& u, const std::string& b)
    {
        return m_identity->authorization(m, u, b);
    };

    m_wake =
        std::make_unique<WakeLine>(*m_scheduler, std::make_unique<io::ScopedHttpClient>(m_sharedHttp),
                                   WakeLine::Settings
                                   {
                                       WakeLine::urlFor(m_config.report.url),
                                       m_config.github.userAgent,
                                       authorizeRequest,
                                       m_config.report.liveTransports
                                   },
                                   std::move(hooks));
    m_wake->start();
}

// A check that began after the hint has found what it was about; one that is under way may have looked too early. Every
// check ends with a report.
void AgentEngine::hinted(std::optional<std::chrono::steady_clock::time_point> check)
{
    if (!check || m_checkBegan > *check || m_selfUpdate->holding())
    {
        return m_outbox->flushFresh();
    }

    if (m_checking)
    {
        m_checkAgain = true;
    }
    else
    {
        checkNow();
    }
}

// Only what the system can't do: what its owner switched off is in the settings.
fleet::Abilities AgentEngine::abilities() const
{
    using fleet::CommandAction;
    using Why = fleet::Abilities::Why;
    const auto os = base::Platform::currentOs();
    fleet::Abilities out = SystemLimits::of(os);

    if (!m_relay || !terminal::Pty::possible())
    {
        out.lack(CommandAction::Terminal, Why::System);
    }

    if (!m_relay)
    {
        out.lack(CommandAction::Manage, Why::System);
    }

    if (os == base::Os::Linux && !os_packages::PackageManagers::detect(m_config.osPackages.manager))
    {
        out.lack(CommandAction::Packages, Why::NoManager);
    }

    if (m_sessions)
    {
        m_sessions->describe(&out);
    }

    return out;
}

base::Json::Object AgentEngine::commandFields() const
{
    base::Json groups = base::Json::Array{};

    for (const std::string& g : m_config.hostGroups)
    {
        groups.push(g);
    }

    base::Json json = base::Json()
                          .set("machine", machineHash())
                          .set("host_groups", std::move(groups))
                          .set("trust_seen", m_trust->seen());

    m_intake->describe(&json);

    if (m_settings->on())
    {
        json.set("settings_seen", m_settings->seen());
    }

    if (m_self && m_self->help())
    {
        json.set("help_seen", m_self->help()->seen());
    }

    if (fleetHasUpdates())
    {
        json.set(
            "updates_seen",
            base::Json().set("policy", m_db.currentPolicySerial().value_or(-1)).set("catalog", m_catalogue->serial()));
    }

    return json.object();
}

void AgentEngine::queueRecord(const base::Json& r)
{
    m_outbox->queue(r.dump());

    const auto path = [this]
    {
        flushReports();
    };

    m_scheduler->post(path);
}

void AgentEngine::flushReports()
{
    joinFleet();
    m_outbox->flush();
}

std::string AgentEngine::installModeFor(const std::string& product) const
{
    const ProductConfig* pc = productConfig(product);

    return pc && !pc->installMode.empty() ? pc->installMode : m_config.installMode;
}

PendingRelease AgentEngine::pending(const std::string& product) const
{
    return PendingRelease::load(m_db, product);
}

void AgentEngine::setPending(const std::string& product, const PendingRelease& p)
{
    PendingRelease::save(m_db, product, p);
}

// Starts a held attended installer in the signed-in user's session. It is verified again first; Updraft cannot see how
// the vendor's installer ends, so nothing is recorded as installed.
void AgentEngine::acceptLicense(const std::string& product, const std::string& licence)
{
    if (!m_acceptedLicenses[product].insert(licence).second)
    {
        return;
    }

    record("info", product, ("licence \"" + licence + "\" accepted by an approved command"));
}

bool AgentEngine::launchInstaller(const std::string& product, const std::string& version, std::string* err)
{
    const PendingRelease release = pending(product);

    const auto fail = [&](std::string m)
    {
        if (err)
        {
            *err = std::move(m);
        }

        return false;
    };

    if (release.reason() != "attended" || (!version.empty() && release.version() != version))
    {
        return fail("no attended installer of " + product + " is waiting");
    }

    if (m_config.scope != Scope::User)
    {
        return fail("an installer with a window can only be started by the per-user agent, not a system service");
    }

    const ProductConfig* pc = productConfig(product);
    const auto parsedVersion = Version::parse(release.version());

    if (!pc || !parsedVersion)
    {
        return fail("unknown product");
    }

    const std::string file = cachePath(product, parsedVersion->toString());

    // the signed manifest's description of the file was saved with the hold; it is parsed as strictly as the manifest
    // itself
    const base::Json& ext = release.member("external");
    std::string perr;
    const auto spec = InstallerSpec::fromJson(ext["installer"], &perr);

    if (!spec)
    {
        return fail("the held installer description is invalid: " + perr);
    }

    Artifact art;
    art.sha256 = ext["sha256"].asString();
    art.size = std::int64_t(ext["size"].asNumber());
    art.url = ext["url"].asString();
    art.installer = *spec;

    if (const std::string why = grantRefusal(product, art); !why.empty())
    {
        return fail(why);
    }

    const ExternalResult result = ExternalInstaller::launch(*spec, file, art.sha256, art.size,
                                                            m_config.platform.substr(0, m_config.platform.find('-')));
    if (!result.ok)
    {
        return fail(result.error);
    }

    PendingRelease np = release;

    np.setTime("launchedAt", m_now());
    setPending(product, np);
    record("info", product,
           ("started the " + parsedVersion->toString() + " installer; Updraft cannot see how it ends"));
    return true;
}

bool AgentEngine::approve(const std::string& product, const std::string& version, const std::string& when,
                          std::string* err)
{
    const auto fail = [err](std::string m)
    {
        if (err)
        {
            *err = std::move(m);
        }

        return false;
    };

    PendingRelease release = pending(product);

    if (release.empty())
    {
        return fail("nothing of " + product + " is waiting for approval");
    }

    const std::string text = version.empty() ? release.version() : version;

    if (release.version() != text)
    {
        return fail(product + " " + text + " is not waiting for approval (" + release.version() + " is)");
    }

    if (HoldRule::fetchedAhead(release.reason()))
    {
        return fail(
            product + " " + text +
            " is downloaded ahead of time and is not this machine's update yet; to install it anyway use: agent install " +
            product + " " + text);
    }

    if (when == "now" || when.empty())
    {
        return approveNow(product, text, release, err);
    }

    if (when == "window")
    {
        return approveForWindow(product, text, release, err);
    }

    // a time the user picked: install then, but never before the publisher's own date
    if (const auto at = InstallSchedule::parseTime(when))
    {
        return approveAt(product, text, release, *at, err);
    }

    return fail("when must be \"now\", \"window\" or a date and time like 2026-12-20T02:00");
}

bool AgentEngine::approveNow(const std::string& product, const std::string& v, PendingRelease p, std::string* err)
{
    const base::TimePoint now = m_now();
    if (const base::TimePoint fl = publisherNext(product, now); fl > now)
    {
        record("info", product,
               ("installing " + v + " now although the publisher scheduled it for " + base::LocalTime::text(fl) +
                " (a manual install)"));
    }

    if (!install(product, v, err))
    {
        return false; // a manual job: runs at once, outside any maintenance window
    }

    p.set("approved", true).set("when", "now");
    setPending(product, p);
    record("info", product, (v + " approved: installing now"));
    return true;
}

bool AgentEngine::approveForWindow(const std::string& product, const std::string& v, PendingRelease p, std::string* err)
{
    const ProductConfig* pc = productConfig(product);
    if (!m_config.maintenanceWindow.enabled && m_config.installSchedule.empty() &&
        !(pc && !pc->installSchedule.empty()))
    {
        if (err)
        {
            *err = "no maintenance window or install schedule is configured; install it now instead";
        }

        return false;
    }

    p.set("approved", true).set("when", "window");
    setPending(product, p);
    record("info", product, (v + " approved: installing in the next maintenance window"));
    reevaluate();
    emitEvent("stateChanged", status());
    return true;
}

bool AgentEngine::approveAt(const std::string& product, const std::string& v, PendingRelease p, base::TimePoint at,
                            std::string* err)
{
    const base::TimePoint now = m_now();

    if (at > StoredValues::addLocalYears(now, 1))
    {
        if (err)
        {
            *err = "that is more than a year away";
        }

        return false;
    }

    p.set("approved", true).setTime("when", at);
    setPending(product, p);

    const base::TimePoint floor = publisherNext(product, now);

    record("info", product,
           (v + " approved: installing at " + base::LocalTime::text(at) +
            (floor > at ? " (not before " + base::LocalTime::text(floor) + ", the publisher's date)" : std::string())));
    reevaluate();
    emitEvent("stateChanged", status());
    return true;
}

bool AgentEngine::skip(const std::string& product, const std::string& version, std::string* err)
{
    if (!productConfig(product))
    {
        if (err)
        {
            *err = "unknown product '" + product + "'";
        }

        return false;
    }

    const PendingRelease release = pending(product);
    const std::string text = version.empty() ? release.version() : version;

    if (!Version::parse(text))
    {
        if (err)
        {
            *err = "which version? nothing is waiting for approval";
        }

        return false;
    }

    m_db.setSetting("skip." + product, text);

    if (release.version() == text)
    {
        setPending(product, {});

        ProductRecord rec = m_db.productOrNew(product);

        if (rec.state == "awaiting-approval")
        {
            rec.state = "idle";
        }

        m_db.upsertProduct(rec);
    }

    record("info", product, ("version " + text + " skipped; a newer version will be offered again"));
    m_installs->prune(product);
    emitEvent("stateChanged", status());
    return true;
}

base::Json AgentEngine::products() const
{
    base::Json array = base::Json::Array{};

    for (const ProductConfig& pc : allProducts())
    {
        array.push(productJson(pc));
    }

    return array;
}

// Its setup keeps a package only when its script offers Change. One of another version would put that version back.
std::string AgentEngine::changeableDir(const ProductConfig& pc) const
{
    const auto product = m_db.product(pc.name);
    std::string dir = m_db.setting("dir." + pc.name);

    if (dir.empty())
    {
        dir = pc.installDir;
    }

    if (!product || product->installedVersion.empty() || pc.self || dir.empty())
    {
        return {};
    }

    const std::string record = dir + "/.updraft";

    if (std::error_code ec; !std::filesystem::is_regular_file(base::Fs::path(record + "/setup.upkg"), ec))
    {
        return {};
    }

    const auto text = base::Fs::readRegular(record + "/state.json", 1 << 20);
    const auto state = text ? base::Json::parse(*text) : std::nullopt;

    return state && (*state)["version"].asString() == product->installedVersion ? dir : std::string();
}

base::Json AgentEngine::productJson(const ProductConfig& pc) const
{
    const auto rec = m_db.product(pc.name);
    base::Json json;

    json.set("name", pc.name)
        .set("channel", rec && !rec->channel.empty() ? rec->channel : pc.channel)
        .set("installed", rec ? rec->installedVersion : std::string())
        .set("previous", rec ? rec->previousVersion : std::string())
        .set("state", rec ? rec->state : std::string("idle"));

    if (const auto it = m_lastResolution.find(pc.name); it != m_lastResolution.end())
    {
        const Resolution& resolution = it->second;
        static const char* names[] = { "none", "install", "upgrade", "downgrade", "blocked" };

        // The resolution is from the last check; what is installed may have changed since (a job has just
        // installed the target). Compare the target with what is installed now, so the list never says
        // "update available" for the version that is already there.
        Resolution::Action action = resolution.action;

        const auto installed =
            rec && !rec->installedVersion.empty() ? Version::parse(rec->installedVersion) : std::nullopt;
        if (resolution.target && action != Resolution::Action::Blocked)
        {
            action = !installed                         ? Resolution::Action::Install
                     : *installed == *resolution.target ? Resolution::Action::None
                     : *installed < *resolution.target  ? Resolution::Action::Upgrade
                                                        : Resolution::Action::Downgrade;
        }

        json.set("action", names[int(action)]);

        if (resolution.target)
        {
            json.set("target", resolution.target->toString());
        }

        json.set("reason", resolution.reason);

        if (resolution.needsPerson)
        {
            json.set("needsPerson", true);
        }
    }

    json.set("installMode", installModeFor(pc.name));
    json.set("repairable", rec && !rec->installedVersion.empty() && !pc.self);

    if (const std::string dir = changeableDir(pc); !dir.empty())
    {
        json.set("changeDir", dir);
    }

    if (const PendingRelease release = pending(pc.name); !release.empty())
    {
        json.set("pending", release.json());
    }

    if (const std::string setting = m_db.setting("skip." + pc.name); !setting.empty())
    {
        json.set("skipped", setting);
    }

    return json;
}

base::Json AgentEngine::status() const
{
    base::Json json;

    json.set("paused", m_paused)
        .set("checking", m_checking)
        .set("queued", int(m_installs->queue().size()))
        .set("state", m_installs->job() ? "working" : (m_checking ? "checking" : "idle"))
        .set("machineId", m_config.machineId)
        .set("platform", m_config.platform);

    if (const auto serial = m_db.currentPolicySerial())
    {
        json.set("policySerial", double(*serial));
    }

    if (const auto policy = Policy::fromJson(m_db.currentPolicyJson()); policy && policy->expires)
    {
        json.set("policyExpires", StoredValues::timeText(*policy->expires));
    }

    if (m_lastCheck)
    {
        json.set("lastCheck", StoredValues::timeText(*m_lastCheck));
    }

    if (!m_lastCheckError.empty())
    {
        json.set("lastCheckError", m_lastCheckError);
    }

    if (m_nothingYet)
    {
        json.set("nothingPublished", true);
    }

    if (const std::string text = deferralReason(); !text.empty())
    {
        json.set("deferred", text);
    }

    if (!m_identity->joined() && MachineCopy::isCopy(m_config.stateDir))
    {
        json.set("copiedVm", true); // why it has to join
    }

    json.set("maintenanceWindow", m_config.maintenanceWindow.enabled);
    json.set("source", m_source->describe()); // never the credentials

    if (!m_config.report.url.empty())
    {
        json.set("reportsQueued", double(m_db.pendingReportCount()));
    }

    if (m_restarts && !m_restarts->view().isNull())
    {
        json.set("restart", m_restarts->view());
    }

    if (const InstallJob* running = m_installs->job())
    {
        base::Json job;

        job.set("id", running->id)
            .set("product", running->spec.product)
            .set("kind", running->spec.kind)
            .set("version", running->spec.version)
            .set("phase", running->phase);
        json.set("job", std::move(job));
    }

    return json;
}

base::Json AgentEngine::history(int limit) const
{
    base::Json array = base::Json::Array{};

    for (const EventRecord& e : m_db.recentEvents(limit))
    {
        base::Json json;

        json.set("ts", e.ts ? base::Time::toIso(*e.ts) : std::string())
            .set("level", e.level)
            .set("product", e.product)
            .set("message", e.message);
        array.push(std::move(json));
    }

    return array;
}

base::Json AgentEngine::jobs(int limit) const
{
    base::Json array = base::Json::Array{};

    for (const JobRecord& j : m_db.recentJobs(limit))
    {
        base::Json json;

        json.set("job", j.id)
            .set("product", j.product)
            .set("kind", j.kind)
            .set("from", j.fromVer)
            .set("version", j.toVer)
            .set("state", j.state)
            .set("phase", j.phase)
            .set("progress", j.progress)
            .set("error", j.error)
            .set("started", j.started ? base::Time::toIso(*j.started, true) : std::string())
            .set("seconds", j.seconds());

        if (j.finished)
        {
            json.set("finished", base::Time::toIso(*j.finished, true));
        }

        array.push(std::move(json));
    }

    return array;
}

const ProductConfig* AgentEngine::InstallSide::productConfig(const std::string& product) const
{
    return m_engine.productConfig(product);
}

std::string AgentEngine::InstallSide::platformFor(const std::string& product) const
{
    return m_engine.platformFor(product);
}

std::string AgentEngine::InstallSide::machineHash() const
{
    return m_engine.machineHash();
}

base::TimePoint AgentEngine::InstallSide::now() const
{
    return m_engine.m_now();
}

const std::string& AgentEngine::InstallSide::consoleLacks() const
{
    return m_engine.consoleLacks();
}

bool AgentEngine::InstallSide::isInOwnPackage(const std::string& product) const
{
    return m_engine.isInOwnPackage(product);
}

std::optional<ExternalResult> AgentEngine::InstallSide::openPart(const std::string& product) const
{
    return m_engine.openPart(product);
}

bool AgentEngine::InstallSide::chosen(const std::string& product) const
{
    return m_engine.m_chosen->find(product) != nullptr;
}

std::string AgentEngine::InstallSide::grantRefusal(const std::string& product, const Artifact& artifact,
                                                   bool rollback) const
{
    return m_engine.grantRefusal(product, artifact, rollback);
}

std::vector<std::string> AgentEngine::InstallSide::servers(const std::string& product, const Artifact& artifact) const
{
    return InstallPermit::servers(m_engine.permitFacts(product, artifact, false));
}

InstallGate::Result AgentEngine::InstallSide::installGate(const std::string& product,
                                                          const PendingRelease& release) const
{
    return m_engine.installGate(product, release);
}

std::string AgentEngine::InstallSide::installMode(const std::string& product) const
{
    return m_engine.installModeFor(product);
}

PolicyTarget AgentEngine::InstallSide::target(const std::string& product) const
{
    return Lookup::value(m_engine.m_targetInfo, product);
}

bool AgentEngine::InstallSide::isTarget(const std::string& product, const std::string& version) const
{
    const auto it = m_engine.m_lastResolution.find(product);

    return it != m_engine.m_lastResolution.end() && it->second.target && it->second.target->toString() == version;
}

bool AgentEngine::InstallSide::stillWanted(const InstallSpec& spec) const
{
    return m_engine.stillWanted(spec);
}

std::string AgentEngine::InstallSide::verifyRelease(const std::string& bytes, const std::string& signature) const
{
    return m_engine.m_trust->trust().verifyRelease(bytes, signature, m_engine.machineHash(), m_engine.m_now());
}

void AgentEngine::InstallSide::fetchTrust(std::function<void()> then)
{
    m_engine.fetchTrust(std::move(then));
}

std::int64_t AgentEngine::InstallSide::trustSerial() const
{
    return m_engine.m_trust->trust().serial();
}

ReleaseSource& AgentEngine::InstallSide::source()
{
    return *m_engine.m_source;
}

SelfUpdate& AgentEngine::InstallSide::selfUpdate()
{
    return *m_engine.m_selfUpdate;
}

void AgentEngine::InstallSide::packageHere(const std::string& sha256, const std::string& path)
{
    if (m_engine.m_nearbyServer)
    {
        m_engine.m_nearbyServer->offer(sha256, path);
    }
}

void AgentEngine::InstallSide::record(const std::string& level, const std::string& product, const std::string& message)
{
    m_engine.record(level, product, message);
}

void AgentEngine::InstallSide::log(const std::string& level, const std::string& product, const std::string& message)
{
    m_engine.log(level, product, message);
}

void AgentEngine::InstallSide::event(const std::string& name, const base::Json& params)
{
    m_engine.emitEvent(name, params);
}

void AgentEngine::InstallSide::changed()
{
    m_engine.emitEvent("stateChanged", m_engine.status());
}

void AgentEngine::InstallSide::report(const InstallJob& job, const std::string& outcome, const std::string& error)
{
    m_engine.queueReport(job, outcome, error);
}

void AgentEngine::InstallSide::queueRecord(const base::Json& record)
{
    m_engine.queueRecord(record);
}

void AgentEngine::InstallSide::jobEnded(const Ended& end)
{
    m_engine.onJobEnded(end);
}

void AgentEngine::InstallSide::jobHeld(const std::string& reason)
{
    m_engine.onJobHeld(reason);
}

void AgentEngine::InstallSide::handedOff(const std::string& product)
{
    m_engine.onHandedOff(product);
}

void AgentEngine::InstallSide::removed(const Ended& end)
{
    m_engine.onRemoved(end);
}

void AgentEngine::InstallSide::dropTarget(const std::string& product)
{
    m_engine.m_targetInfo.erase(product);
    m_engine.m_lastResolution.erase(product);
}

} // namespace updraft::agent
