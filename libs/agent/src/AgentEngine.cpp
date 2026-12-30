#include "updraft/agent/AgentEngine.h"

#include "CachedFile.h"
#include "EngineCommands.h"
#include "EngineJob.h"
#include "Lookup.h"
#include "StateDbReportStore.h"
#include "updraft/agent/AgentIo.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/ComputerProbe.h"
#include "updraft/agent/ConsoleUser.h"
#include "updraft/agent/Enrolment.h"
#include "updraft/agent/ExternalInstaller.h"
#include "updraft/agent/ExternalResult.h"
#include "updraft/agent/FilePart.h"
#include "updraft/agent/GuestProbe.h"
#include "updraft/agent/HoldRule.h"
#include "updraft/agent/InstallLogs.h"
#include "updraft/agent/MachineCopy.h"
#include "updraft/agent/ManagedSystem.h"
#include "updraft/agent/NearbyPass.h"
#include "updraft/agent/NetworkCard.h"
#include "updraft/agent/OpenPrograms.h"
#include "updraft/agent/OwnPackage.h"
#include "updraft/agent/OwnParts.h"
#include "updraft/agent/OwnUpdate.h"
#include "updraft/agent/PackageCache.h"
#include "updraft/agent/PackageManager.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/agent/ServicePart.h"
#include "updraft/agent/ServiceSpec.h"
#include "updraft/agent/ServiceUnit.h"
#include "updraft/agent/SessionApp.h"
#include "updraft/agent/SessionHelper.h"
#include "updraft/agent/StoredValues.h"
#include "updraft/agent/SystemLimits.h"
#include "updraft/agent/SystemParts.h"
#include "updraft/agent/SystemServices.h"
#include "updraft/agent/TelemetryCollector.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Error.h"
#include "updraft/base/Fs.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Os.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/ProgressText.h"
#include "updraft/base/Result.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/GuestTools.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/model/InstallGate.h"
#include "updraft/model/InstallPermit.h"
#include "updraft/model/PolicyTarget.h"
#include "updraft/model/RootChain.h"
#include "updraft/model/UndoRule.h"
#include "updraft/package/Delta.h"
#include "updraft/settings/OwnSettings.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/swap/SwapPlan.h"
#include "updraft/terminal/Pty.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/StateJournalSink.h"
#include "WorkerHost.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <thread>

namespace updraft::agent
{

namespace
{

using Version = base::Version;

constexpr double kPrepareShare = 0.3; // of the install phase: copying, checking and unpacking the package

}

// The file name a download is shown with: the URL's last path segment, decoded.
std::string AgentEngine::downloadName(const std::string& url)
{
    const auto parsedUrl = base::Url::parse(url);

    if (!parsedUrl)
    {
        return url;
    }

    const std::string& path = parsedUrl->path();

    return base::Url::percentDecode(path.substr(path.find_last_of('/') + 1));
}

AgentEngine::AgentEngine(AgentConfig config, AgentIo io)
    : m_config(std::move(config)),
      m_sharedHttp(io.http),
      m_scheduler(std::make_unique<io::ScopedScheduler>(io.scheduler)),
      m_reactor(io.reactor),
      m_http(std::make_unique<io::ScopedHttpClient>(io.http)),
      m_client(m_config.github, *m_http),
      m_downloads(*m_http, *m_scheduler, &m_db),
      m_timer(*m_scheduler),
      m_selfUpdate(std::make_unique<SelfUpdate>(m_config, m_db, *m_scheduler, static_cast<SelfUpdate::Host&>(*this))),
      m_dueTimer(*m_scheduler),
      m_settingsTimer(*m_scheduler),
      m_openTimer(*m_scheduler),
      m_pauseTimer(*m_scheduler),
      m_logTimer(*m_scheduler),
      m_metered(std::move(io.metered)),
      m_relay(std::move(io.relay)),
      m_machine(std::move(io.machine))
{
    makeCatalogue();
    makeMembership();
    m_outbox = makeOutbox();
    makeSource();
    connectTimers();
    connectDownloads();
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

    auto options = m_downloads.options();
    options.maxBytesPerSec = m_config.maxBytesPerSec;

    m_downloads.setOptions(options);
    m_source = m_config.source.kind == "https"
                   ? ReleaseSource::staticHost(m_config.source.url, m_config.source.authorization, *m_http,
                                               m_config.github.userAgent)
                   : ReleaseSource::gitHub(m_client, m_config.policyRepo, m_config.policyRef);

    const auto requestFactory = [this](const std::string& url)
    {
        return m_source->downloadRequest(url);
    };

    m_downloads.setRequestFactory(requestFactory);
}

void AgentEngine::connectTimers()
{
    const auto onCheckDue = [this]
    {
        if (m_packages)
        {
            m_packages->upkeep(base::Time::now());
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
    m_logTimer.setRepeating(true);

    const auto onLogDue = [this]
    {
        if (m_job && m_job->logStream)
        {
            m_job->logStream->tick();
        }
    };

    m_logTimer.setCallback(onLogDue);
    m_pauseTimer.setRepeating(true);

    const auto onPauseDue = [this]
    {
        expirePauses();
    };

    m_pauseTimer.setCallback(onPauseDue);
}

void AgentEngine::connectDownloads()
{
    DownloadManager::Events events;

    events.progress = [this](const DownloadProgress& download)
    {
        onDownloadProgress(download);
    };

    events.finished = [this](int id, const std::string&)
    {
        onDownloadFinished(id);
    };

    events.failed = [this](int id, const base::Error& error)
    {
        onDownloadFailed(id, error);
    };

    m_downloads.setEvents(std::move(events));
}

void AgentEngine::onDownloadProgress(const DownloadProgress& download)
{
    if (!m_job || m_job->downloadId != download.id)
    {
        return;
    }

    const double fraction = download.total > 0 ? double(download.received) / double(download.total) : 0;
    base::Json extra;

    extra.set("bytes", double(download.received))
        .set("total", double(download.total))
        .set("rate", download.bytesPerSec);

    if (download.bytesPerSec > 0 && download.total > 0)
    {
        extra.set("eta", double(download.total - download.received) / download.bytesPerSec);
    }

    progress(*m_job, "download", fraction, "Downloading " + m_job->artifact.asset, std::move(extra));
}

void AgentEngine::onDownloadFinished(int id)
{
    if (!m_job || m_job->downloadId != id || m_job->phase != "download")
    {
        return;
    }

    if (!m_job->deltaPath.empty())
    {
        finishDelta(*m_job);
        return;
    }

    if (!m_job->wayBack.empty())
    {
        noteOwnDeb(m_job->from, m_job->wayBack, {});
        m_job->phase = "install";
        handOffSelfUpdate(*m_job, installMode(m_job->from, m_job->target));
        return;
    }

    phasePreflight(*m_job);
}

void AgentEngine::onDownloadFailed(int id, const base::Error& error)
{
    if (!m_job || m_job->downloadId != id || m_job->phase != "download")
    {
        return;
    }

    if (m_job->downloadPaused)
    {
        return; // stopped by a pause; the .part file waits for the resume
    }

    if (m_job->cancel)
    {
        failJob("download", "cancelled");
        return;
    } // stopped: no fallback to the full package

    if (!m_job->wayBack.empty())
    {
        noWayBack(error.message);
        return;
    }

    if (!m_job->deltaPath.empty())
    {
        // a delta is only an optimisation: any problem falls back to the full package
        Job& job = *m_job;

        log("warn", job.spec.product, "delta download failed (" + error.message + "); downloading the full package");
        base::Fs::remove(job.deltaPath);
        job.deltaPath.clear();
        downloadFull(job);
        return;
    }

    failJob("download", error.message);
}

AgentEngine::~AgentEngine()
{
    m_nearbyServer.reset();
    m_bootServer.reset();
    m_packageProducts.reset();
    m_packages.reset();
    m_vms.reset();
    m_posture.reset();
    m_system.reset();
    m_disks.reset();
    m_accounts.reset();
    m_self.reset();
    m_adminTerms.reset();
    m_accountKeeper.reset();
    m_desk.reset();
    m_terminal.reset();
    m_manage.reset();
    m_bundles.reset();
    m_scriptCancel = true;

    if (m_scriptThread.joinable())
    {
        m_scriptThread.join();
    }

    if (m_job)
    {
        m_job->cancel = true;
        m_job->stopHealth = true;
        m_job->joinWorker();
    }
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
    return packageCache().path(product, version);
}

PackageCache AgentEngine::packageCache() const
{
    return PackageCache(m_config.stateDir + "/cache", m_config.platform);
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

    // the agent's own lines about the running job belong in its install log too
    if (m_job && m_job->logStream && product == m_job->spec.product)
    {
        m_job->logStream->line("[" + level + "] " + message, level == "error" || level == "warn");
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

    recoverInterrupted();
    dropUnfinishedChoices();
    m_secrecy = std::make_unique<ScriptSecrecy>(*m_identity, machineHash());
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
            m_failedTarget[configured.name] = bad; // an automatic self-rollback is not retried on its own
        }
    }
}

void AgentEngine::startParts()
{
    m_selfUpdate->resume();
    refreshOwn();
    resumeFetch();
    startBootServer();
    startNearby();
    startPackageRunner();
    startVmRunner();
    startDeskBroker();
    startTerminalBroker();
    startManageBroker();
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

// The agent's own .deb can be replaced only when the one that is installed is here, to put it back: from its own
// update, or else from its approved release.
void AgentEngine::phaseWayBack(Job& j, const std::string& mode)
{
    if (OwnPackage::debIsHeld(m_config))
    {
        return failJob("install", std::string("somebody holds the package ") + OwnPackage::kDeb + " at its version");
    }

    if (ownDebIsHere(j))
    {
        return handOffSelfUpdate(j, mode);
    }

    progress(j, "resolve", 1, "Looking for " + j.from + ", to be able to go back to it");

    const ProductConfig* pc = productConfig(j.spec.product);

    const auto verify = [this](const std::string& bytes, const std::string& signature)
    {
        return m_trust->trust().verifyRelease(bytes, signature, machineHash(), m_now());
    };

    const auto onFound = [this, id = j.id](const base::Result<ApprovedPackage::Found>& found)
    {
        if (!m_job || m_job->id != id)
        {
            return;
        }

        return found ? downloadWayBack(*m_job, *found) : noWayBack(found.error().message);
    };

    ApprovedPackage(*m_source, verify)
        .find({ pc->name, pc->repo, pc->tagPrefix + j.from, j.from, platformFor(pc->name) }, onFound);
}

bool AgentEngine::ownDebIsHere(const Job& j) const
{
    const auto known = base::Json::parse(m_db.setting(kOwnDebs));
    const std::string& sha = known ? (*known)[j.from].asString() : std::string();

    return !sha.empty() &&
           base::Crypto::toHex(base::Sha256::file(cachePath(j.spec.product, j.from)).value_or("")) == sha;
}

void AgentEngine::noteOwnDeb(const std::string& version, const std::string& sha256, const std::string& other)
{
    const auto known = base::Json::parse(m_db.setting(kOwnDebs));
    base::Json now = base::Json::Object{};

    if (known && !other.empty() && known->contains(other))
    {
        now.set(other, (*known)[other]);
    }

    m_db.setSetting(kOwnDebs, now.set(version, base::Text::lower(sha256)).dump());
}

void AgentEngine::downloadWayBack(Job& j, const ApprovedPackage::Found& found)
{
    DownloadRequest request;
    request.request = m_source->downloadRequest(found.asset);
    request.destPath = cachePath(j.spec.product, j.from);
    request.expectedSize = found.artifact.size;
    request.expectedSha256 = found.artifact.sha256;

    j.wayBack = found.artifact.sha256;
    base::Fs::remove(request.destPath);
    progress(j, "download", 0, "Downloading " + j.from + ", to be able to go back to it");
    j.downloadId = m_downloads.enqueue(request);
}

void AgentEngine::noWayBack(const std::string& why)
{
    failJob("install", "the package of the installed version can't be got, so there would be no way back (" + why +
                           "). Nothing was changed: install the newer .deb by hand");
}

void AgentEngine::handOffSelfUpdate(Job& j, const std::string& mode)
{
    std::string err;
    if (!m_selfUpdate->handOff(swapPlan(j, mode), j.id, &err))
    {
        failJob("install", err);
        return;
    }

    if (OwnPackage::isDeb(m_config))
    {
        noteOwnDeb(j.spec.version, j.artifact.sha256, j.from); // the way back of the update after this one
    }

    record("info", j.spec.product, "handing " + j.from + " -> " + j.spec.version + " to updraft-swap; restarting");
    endInstallLog(j, "handed-off"); // updraft-swap finishes it; the restarted agent reports the new version

    const std::string product = j.spec.product;

    jobGone();
    emitEvent("stateChanged", status());
    requestRestart(product);

    if (!busy())
    {
        notifyIdle();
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

base::Json AgentEngine::jobFinishedEvent(const Job& j, bool ok, const std::string& state, const std::string& error,
                                         double seconds)
{
    base::Json json;

    json.set("job", j.id)
        .set("product", j.spec.product)
        .set("kind", j.spec.kind)
        .set("version", j.spec.version)
        .set("ok", ok)
        .set("state", state)
        .set("error", error)
        .set("seconds", seconds);
    return json;
}

// The stored record of a product, or a new one that has only its name.
ProductRecord AgentEngine::productRecord(const std::string& name) const
{
    ProductRecord record = m_db.product(name).value_or(ProductRecord{});
    record.name = name;

    return record;
}

base::Json AgentEngine::vendorRecordFor(const Job& j)
{
    base::Json json;

    if (!j.application.empty())
    {
        json.set("application", j.application).set("identifier", j.identifier);
    }

    json.set("version", j.spec.version)
        .set("installer", j.artifact.installer->toJson())
        .set("sha256", j.artifact.sha256)
        .set("size", double(j.artifact.size))
        .set("file", j.pkgPath);
    return json;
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
        m_failedTarget.erase(product);
    }
    else
    {
        m_failedTarget[product] = version;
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
        pump();
    }

    if (std::exchange(m_checkWhenSettled, false))
    {
        checkNow();
    }
}

selfswap::SwapPlan AgentEngine::swapPlan(const Job& j, const std::string& mode) const
{
    const ProductConfig* pc = productConfig(j.spec.product);
    selfswap::SwapPlan plan;
    plan.product = j.spec.product;
    plan.package = j.pkgPath;
    plan.sha256 = j.artifact.sha256;
    plan.instDir = pc->installDir;
    plan.from = j.from;
    plan.to = j.spec.version;
    plan.mode = mode;
    plan.agentPid =
        m_config.selfAgentPid == 0 ? base::Process::currentPid() : std::max<std::int64_t>(0, m_config.selfAgentPid);
    plan.restartCommand = m_config.selfRestartCommand.empty() ? ServiceUnit::defaultRestartCommand(m_config.scope)
                                                              : m_config.selfRestartCommand;
    plan.stopCommand =
        m_config.selfStopCommand.empty() ? ServiceUnit::defaultStopCommand(m_config.scope) : m_config.selfStopCommand;
    plan.confirmTimeoutMs = pc->selfSwapTimeoutMs;

    if (platformFor(j.spec.product) != m_config.platform)
    {
        plan.installer = OwnPackage::installer(m_config);
        plan.previous = OwnPackage::installed(m_config);
    }

    if (OwnPackage::isDeb(m_config) && !plan.installer.empty())
    {
        plan.format = "deb";
        plan.previous = cachePath(j.spec.product, j.from);
    }

    plan.system = m_config.system;
    plan.allowForeignTarget = m_config.allowForeignTarget;
    return plan;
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
    pump();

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

    ProductRecord rec = productRecord(product);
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
        if (removing(pc.name))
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
            scheduleFetchAhead(pc, PolicyTarget::fetchAhead(policy, ctx, res, Lookup::value(m_failedTarget, pc.name)),
                               blocked, enqueued, wanted);
        }

        releaseUnwanted(pc.name, wanted);
    }

    if (m_packageProducts)
    {
        m_packageProducts->setProducts(systemProducts());
    }

    if (m_packageProducts)
    {
        const auto fleet = [this](const ProductConfig& pc)
        {
            return resolveContext(pc);
        };

        m_packageProducts->apply(policy, fleet, { deferral, m_now(), m_config.checkIntervalMinutes });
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

bool AgentEngine::hasJobFor(const std::string& product) const
{
    if (m_job && m_job->spec.product == product)
    {
        return true;
    }

    const auto hasProduct = [&](const Spec& s)
    {
        return s.product == product;
    };

    return std::ranges::any_of(m_queue, hasProduct);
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
    if (const auto it = m_unvouched.find(name); it != m_unvouched.end() && it->second != m_trust->trust().serial())
    {
        m_unvouched.erase(it);
        m_failedTarget.erase(name);
    }

    if (kind.empty() || Lookup::value(m_failedTarget, name) == target)
    {
        return false; // failed before: wait for a manual action or a new target
    }

    std::string err;

    if (pc.self ||
        kind == "rollback") // the agent's own package and moves off a recalled version are never held, only deferred
    {
        return deferral.empty() && enqueue(Spec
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

    Spec spec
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
bool AgentEngine::releaseHeld(const std::string& product, const std::string& v, const PolicyTarget& ti, Spec& spec)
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

    if (blocked || enqueued || hasJobFor(name) || m_db.setting("skip." + name) == pv)
    {
        return;
    }

    if (!release.empty() && !HoldRule::fetchedAhead(pr))
    {
        return;
    }

    Spec spec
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

    ProductRecord record = productRecord(product);

    if (record.state == "awaiting-approval" || record.state == "ready")
    {
        record.state = "idle";
    }

    m_db.upsertProduct(record);
    pruneCache(product);
    emitEvent("stateChanged", status());
}

bool AgentEngine::enqueue(const Spec& spec, std::string* err)
{
    if (spec.kind != "uninstall" && !productConfig(spec.product))
    {
        if (err)
        {
            *err = "unknown product '" + spec.product + "'";
        }

        return false;
    }

    if (!Version::parse(spec.version))
    {
        if (err)
        {
            *err = "'" + spec.version + "' is not a valid version";
        }

        return false;
    }

    const auto same = [&](const Spec& s)
    {
        return s.product == spec.product && s.version == spec.version &&
               (s.kind == "uninstall") == (spec.kind == "uninstall");
    };

    if ((m_job && same(m_job->spec)) || std::ranges::any_of(m_queue, same))
    {
        return true; // already under way
    }

    m_queue.push_back(spec);

    if (m_queue.back().logId.empty())
    {
        m_queue.back().logId = m_commandLogId;
    }

    pump();
    return true;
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

    if (const std::string why = refusedByPolicy(product, *target); !why.empty())
    {
        if (err)
        {
            *err = why;
        }

        return false;
    }

    if (removing(product))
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

    m_failedTarget.erase(product); // an explicit request overrides the failure back-off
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
    std::string text = version;

    if (text.empty())
    {
        const auto rec = m_db.product(product);

        if (!rec || rec->previousVersion.empty())
        {
            return refused(err, "no previous version recorded for '" + product + "'");
        }

        text = rec->previousVersion;
    }

    const auto target = Version::parse(text);

    if (!target)
    {
        return refused(err, "'" + text + "' is not a valid version");
    }

    // An explicit target must be older; with none, "rollback" undoes the last change (after a downgrade that is newer).
    if (const auto rec = m_db.product(product); !version.empty() && rec && !rec->installedVersion.empty())
    {
        if (const auto installed = Version::parse(rec->installedVersion); installed && !(*target < *installed))
        {
            return refused(err, text + " is not older than the installed " + rec->installedVersion + ": use install");
        }
    }

    if (const std::string why = refusedByPolicy(product, *target); !why.empty())
    {
        return refused(err, why);
    }

    if (const std::string why = vendorRollbackRefusal(product); !why.empty())
    {
        return refused(err, why);
    }

    m_failedTarget.erase(product);
    m_db.setSetting("self.bad." + product, {});
    return enqueue({ product, text, "rollback", false }, err);
}

// Manual installs and rollbacks may go anywhere except to a version the (signature-checked, stored) policy recalled.
std::string AgentEngine::refusedByPolicy(const std::string& product, const Version& v) const
{
    const auto policy =
        Policy::fromJson(m_db.currentPolicyJson()); // also one whose signer has gone since: a recall only ever forbids

    if (!policy)
    {
        return {};
    }

    const ProductPolicy* pp = policy->product(product);
    if (pp && pp->isRecalled(v))
    {
        return product + " " + v.toString() + " was recalled by the policy";
    }

    return {};
}

std::string AgentEngine::undoRefusal(const std::string& product, const Version& from, const Version& to) const
{
    const auto rec = m_db.product(product);
    const bool here = rec && Version::parse(rec->installedVersion) == from;
    const auto previous = here ? Version::parse(rec->previousVersion) : std::nullopt;
    const auto at = here ? m_db.lastInstalled(product, rec->installedVersion) : std::nullopt;

    return UndoRule::refusal(
        { from, to, previous, m_db.setting("undo.allowed." + product) == "1", at, m_config.undoWindowHours },
        base::Time::now());
}

bool AgentEngine::cancel(int jobId)
{
    if (!m_job || m_job->id != jobId)
    {
        return false;
    }

    m_job->cancel = true;

    if (m_job->phase == "download")
    {
        stopDownload(*m_job);
        failJob("download", "cancelled");
    }

    return true;
}

int AgentEngine::waitingJobs() const
{
    const auto matches = [](const Spec& s)
    {
        return !s.held;
    };

    return int(std::ranges::count_if(m_queue, matches));
}

void AgentEngine::jobGone()
{
    m_job.reset();

    if (waitingJobs() == 0)
    {
        m_inARow = 0;
    }
}

bool AgentEngine::stillWanted(const Spec& spec) const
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

void AgentEngine::dropUnwanted()
{
    const auto matches = [this](const Spec& s)
    {
        if (stillWanted(s))
        {
            return false;
        }

        record("info", s.product, s.version + " is no longer installed: it is not what this machine should have now");
        return true;
    };

    std::erase_if(m_queue, matches);
}

void AgentEngine::pump()
{
    if (!m_job)
    {
        dropUnwanted();
    }

    const auto matches = [](const Spec& s)
    {
        return !s.held;
    };

    const auto next = std::ranges::find_if(m_queue, matches);

    if (m_job || next == m_queue.end() || m_selfUpdate->holding())
    {
        return;
    }

    m_job = std::make_unique<Job>();
    m_job->spec = *next;
    m_queue.erase(next);
    ++m_inARow;

    const auto rec = m_db.product(m_job->spec.product);

    m_job->from = rec ? rec->installedVersion : std::string();
    m_job->target = *Version::parse(m_job->spec.version);
    m_job->id = m_db.createJob(m_job->spec.product, m_job->spec.kind, m_job->from, m_job->spec.version);
    m_job->clock.restart();
    m_job->clock.seedTotalSeconds(m_db.typicalJobSeconds(m_job->spec.product));

    const bool removal = m_job->spec.kind == "uninstall";

    if (removal)
    {
        record("info", m_job->spec.product, "removing " + m_job->spec.version);
    }
    else
    {
        record("info", m_job->spec.product,
               m_job->spec.kind + " " + (m_job->from.empty() ? std::string("(none)") : m_job->from) + " -> " +
                   m_job->spec.version + " started" + (m_job->spec.automatic ? " (policy)" : " (manual)"));
    }

    ProductRecord record = rec.value_or(ProductRecord{});
    record.name = m_job->spec.product;
    record.state = removal ? "removing" : "updating";

    m_db.upsertProduct(record);
    beginInstallLog(*m_job);
    emitEvent("stateChanged", status());

    if (removal)
    {
        phaseRemove(*m_job);
    }
    else
    {
        phaseResolve(*m_job);
    }
}

// report.install_logs: the job's log goes to the fleet server as it is written. Off by default: it can name paths.
void AgentEngine::beginInstallLog(Job& j)
{
    if (!m_config.report.installLogs || m_config.report.url.empty())
    {
        return;
    }

    InstallLogStream::Job info
    {
        machineHash(),
        j.spec.logId.empty() ? InstallLogStream::newLogId() : j.spec.logId,
        j.spec.product,
        j.spec.version,
        j.spec.kind
    };

    const auto sendRecord = [this](const base::Json& r)
    {
        queueRecord(r);
    };

    j.logStream = std::make_unique<InstallLogStream>(std::move(info), std::size_t(m_config.scripts.maxOutputKib) * 1024,
                                                     sendRecord);
    j.logStream->begin();
    j.logStream->line(j.spec.kind + " " + (j.from.empty() ? std::string("(none)") : j.from) + " -> " + j.spec.version +
                      (j.spec.automatic ? " (policy)" : " (manual)"));
    m_logTimer.start(std::chrono::milliseconds(1000));
}

void AgentEngine::endInstallLog(Job& j, const std::string& state)
{
    if (!j.logStream)
    {
        return;
    }

    j.logStream->end(state);
    j.logStream.reset();
    m_logTimer.stop();
}

void AgentEngine::jobLine(Job& j, const std::string& line, bool error)
{
    emitEvent("jobLog", base::Json().set("job", j.id).set("line", line));

    if (j.logStream)
    {
        j.logStream->line(line, error);
    }
}

// Where a phase begins and ends on the bar of the whole job.
std::pair<double, double> AgentEngine::shareOf(const std::string& phase)
{
    static const std::map<std::string, std::pair<double, double>, std::less<>> range =
    {
        {
            "resolve",
            { 0.0, 0.05 }
        },
        {
            "download",
            { 0.05, 0.55 }
        },
        {
            "preflight",
            { 0.55, 0.6 }
        },
        {
            "install",
            { 0.6, 0.95 }
        },
        {
            "health",
            { 0.95, 1.0 }
        }
    };

    const auto it = range.find(phase);

    return it == range.end() ? std::pair{ 0.0, 1.0 } : it->second;
}

void AgentEngine::progress(Job& j, const std::string& phase, double f, const std::string& detail, base::Json extra)
{
    if (phase == "download" || phase == "install" || phase == "resolve")
    {
        j.phase = phase;
    }

    const auto r = shareOf(phase);
    const double shown = j.clock.update(r.first + (r.second - r.first) * std::clamp(f, 0.0, 1.0));

    // always passed on: a new phase, a new preparation stage (copying / checking / unpacking), the end of a phase
    const std::string stage = extra["stage"].asString();
    const bool force = phase != j.lastPhase || f >= 1 || (!stage.empty() && stage != j.lastStage);

    j.lastPhase = phase;

    if (!stage.empty())
    {
        j.lastStage = stage;
    }

    j.shown = shown;

    if (!j.throttle.due(force))
    {
        return;
    }

    m_db.updateJob(j.id, "running", phase, shown, {});
    extra.set("phaseProgress", std::clamp(f, 0.0, 1.0))
        .set("elapsed", j.clock.elapsedMs() / 1000.0)
        .set("remaining", j.clock.remainingSeconds())
        .set("job", j.id)
        .set("product", j.spec.product)
        .set("kind", j.spec.kind)
        .set("version", j.spec.version)
        .set("phase", phase)
        .set("progress", shown)
        .set("detail", detail);

    if (const int all = m_inARow + waitingJobs(); all > 1)
    {
        extra.set("number", m_inARow).set("of", all); // the second of five
    }

    emitEvent("jobProgress", extra);
}

void AgentEngine::phaseResolve(Job& j)
{
    if (isInOwnPackage(j.spec.product))
    {
        phaseFeature(j);
        return;
    }

    const ProductConfig* pc = productConfig(j.spec.product);

    progress(j, "resolve", 0, "Looking up release " + j.spec.version);

    const auto onFound = [this, id = j.id](base::Result<Release> rel)
    {
        if (m_job && m_job->id == id)
        {
            onRelease(*m_job, std::move(rel));
        }
    };

    m_source->releaseByTag(pc->name, pc->repo, pc->tagPrefix + j.spec.version, onFound);
}

// The release is found: fetch its manifest and the manifest's signature.
void AgentEngine::onRelease(Job& j, base::Result<Release> rel)
{
    if (!rel.ok())
    {
        failJob("resolve", rel.error().message);
        return;
    }

    j.release = *rel;

    const auto [ma, sa] = ReleaseDocuments::of(j.release, j.spec.product);

    if (!ma || !sa)
    {
        failJob("resolve", "release has no approved manifest");
        return;
    }

    auto callback = [this, id = j.id, sa = sa](base::Result<std::string> mb)
    {
        if (!m_job || m_job->id != id)
        {
            return;
        }

        if (!mb.ok())
        {
            failJob("resolve", mb.error().message);
            return;
        }

        auto onManifestSignature = [this, id, manifestBytes = *mb](base::Result<std::string> sb)
        {
            if (!m_job || m_job->id != id)
            {
                return;
            }

            if (!sb.ok())
            {
                failJob("resolve", sb.error().message);
                return;
            }

            acceptManifest(*m_job, manifestBytes, *sb);
        };

        m_source->fetchAsset(*sa, std::move(onManifestSignature));
    };

    m_source->fetchAsset(*ma, std::move(callback));
}

// The signature is checked over the raw bytes before the manifest is parsed; then the manifest must describe this job.
void AgentEngine::acceptManifest(Job& job, const std::string& bytes, const std::string& sig)
{
    const std::string bad = m_trust->trust().verifyRelease(bytes, sig, machineHash(), m_now());

    if (!bad.empty() && !job.trustAsked)
    {
        // whoever signed it may be newer than the file known here
        job.trustAsked = true;

        auto then = [this, id = job.id, bytes, sig]
        {
            if (m_job && m_job->id == id)
            {
                acceptManifest(*m_job, bytes, sig);
            }
        };

        return fetchTrust(std::move(then));
    }

    job.unvouched = !bad.empty();

    if (job.unvouched)
    {
        failJob("verify", "manifest signature: " + bad);
        return;
    }

    std::string parseError;
    const auto manifest = Manifest::fromJson(bytes, &parseError);

    if (!manifest)
    {
        failJob("verify", "manifest invalid: " + parseError);
        return;
    }

    if (const std::string why = manifestRefusal(job, *manifest); !why.empty())
    {
        failJob("verify", why);
        return;
    }

    const Artifact& artifact = *manifest->artifactFor(platformFor(job.spec.product)); // there is one, or it was refused

    if (artifact.external())
    {
        job.hosts = InstallPermit::servers(permitFacts(job.spec.product, artifact, false));
    }

    if (artifact.url.empty() && !job.release.asset(artifact.asset))
    {
        failJob("resolve", "release is missing asset " + artifact.asset);
        return;
    }

    job.manifest = *manifest;
    job.artifact = artifact;
    phaseDownload(job);
}

// Whether this job may install what the manifest describes: "" = yes.
std::string AgentEngine::manifestRefusal(const Job& job, const Manifest& manifest)
{
    // The tag chooses the release, the signed manifest decides what it is: they must agree.
    if (manifest.product != job.spec.product || manifest.version != job.target)
    {
        return "manifest describes " + manifest.product + " " + manifest.version.toString() + ", expected " +
               job.spec.product + " " + job.spec.version;
    }

    if (manifest.minAgent && *manifest.minAgent > OwnUpdate::running())
    {
        return "requires agent " + manifest.minAgent->toString() + " or newer";
    }

    if (job.spec.product == OwnParts::kConsole && !consoleLacks().empty())
    {
        return SoftwareOffer::text(consoleLacks());
    }

    const std::string platform = platformFor(job.spec.product);
    const Artifact* artifact = manifest.artifactFor(platform);

    if (!artifact)
    {
        return "no artifact for " + platform;
    }

    if (std::string why = versionRefusal(job, manifest); !why.empty())
    {
        return why;
    }

    if (std::string why = grantRefusal(job.spec.product, *artifact, job.spec.kind == "rollback"); !why.empty())
    {
        return why;
    }

    if (artifact->external() && artifact->installer->attended && m_config.scope == Scope::System &&
        m_chosen->find(job.spec.product))
    {
        return "its installer needs an administrator at the machine: this agent runs in the background";
    }

    return {};
}

// Whether the release may replace the installed version: "" = yes.
std::string AgentEngine::versionRefusal(const Job& j, const Manifest& m)
{
    if (j.from.empty())
    {
        return {};
    }

    const auto cur = Version::parse(j.from);

    if (!cur)
    {
        return {};
    }

    if (*cur < j.target && !m.upgradeFrom.contains(*cur))
    {
        return j.spec.version + " cannot be installed over " + j.from + " (upgrade_from " + m.upgradeFrom.toString() +
               ")";
    }

    // A manual downgrade needs the target release's consent. Downgrades the signed policy decided (recall -> previous,
    // pins) and the automatic rollback after a failed health check do not. One exception: undoing a recent update,
    // i.e. going back to the version installed just before (see undoRefusal for the exact conditions).
    if (!(j.target < *cur) || m.downgradeAllowed || j.spec.automatic)
    {
        return {};
    }

    if (const std::string notUndo = undoRefusal(j.spec.product, *cur, j.target); !notUndo.empty())
    {
        return j.spec.version +
               " does not allow manual downgrades (its release was not published with --allow-downgrade), and this is not an undo "
               "of a recent update: " +
               notUndo + ". To go back to it anyway, pin it in the policy (updraftctl policy pin)";
    }

    record("info", j.spec.product,
           "going back from " + j.from + " to " + j.spec.version + ": allowed as an undo of a recent update");
    return {};
}

void AgentEngine::phaseDownload(Job& j)
{
    j.phase = "download";
    j.pkgPath = cachePath(j.spec.product, j.spec.version);

    if (base::Fs::existsAny(j.pkgPath) && CachedFile::matches(j.pkgPath, j.artifact))
    {
        progress(j, "download", 1, "Using cached package");
        phasePreflight(j);
        return;
    }

    base::Fs::remove(j.pkgPath); // stale or corrupt cache entry
    j.nearby = m_nearby && !j.artifact.external();

    if (!j.nearby)
    {
        return downloadFromSource(j);
    }

    progress(j, "download", 0, "Asking the machines nearby for " + j.artifact.asset);
    m_nearby->start({ j.artifact.sha256, j.artifact.size, j.pkgPath });
}

void AgentEngine::downloadFromSource(Job& j)
{
    j.nearby = false;

    // Delta shortcut: when the manifest lists a delta from the version that is installed, the package for that version
    // is still in the cache, and the delta is smaller than the full package, fetch only the difference.
    if (!j.from.empty() && j.spec.kind != "rollback")
    {
        const auto fromV = Version::parse(j.from);
        const DeltaRef* delta = fromV ? j.artifact.deltaFrom(*fromV) : nullptr;
        const ReleaseAsset* asset = delta ? j.release.asset(delta->asset) : nullptr;
        if (delta && asset && delta->size < j.artifact.size && base::Fs::existsAny(cachePath(j.spec.product, j.from)))
        {
            j.deltaPath = j.pkgPath + ".udelta";

            DownloadRequest dr;
            dr.request = m_source->downloadRequest(*asset);
            dr.destPath = j.deltaPath;
            dr.expectedSize = delta->size;
            dr.expectedSha256 = delta->sha256;

            progress(j, "download", 0, "Downloading update (" + delta->asset + " instead of " + j.artifact.asset + ")",
                     base::Json()
                         .set("delta", true)
                         .set("deltaBytes", double(delta->size))
                         .set("fullBytes", double(j.artifact.size)));
            j.downloadId = m_downloads.enqueue(dr);
            return;
        }
    }

    downloadFull(j);
}

// The delta arrived (size and hash already verified by the download manager): rebuild the package from the cached
// base. The *full* package hash from the signed manifest is checked again; anything wrong falls back to a full
// download.
void AgentEngine::finishDelta(Job& j)
{
    progress(j, "download", 1, "Rebuilding the package from the delta");

    const std::string base = cachePath(j.spec.product, j.from);
    const auto result = pkg::Delta::apply(base, j.deltaPath, j.pkgPath);

    base::Fs::remove(j.deltaPath);
    j.deltaPath.clear();

    if (result && CachedFile::matches(j.pkgPath, j.artifact))
    {
        log("info", j.spec.product, "package rebuilt from a delta");
        phasePreflight(j);
        return;
    }

    log("warn", j.spec.product,
        "delta could not be used (" + (result ? std::string("hash mismatch") : result.error().message) +
            "); downloading the full package");
    base::Fs::remove(j.pkgPath);
    downloadFull(j);
}

void AgentEngine::downloadFull(Job& j)
{
    DownloadRequest dr;

    if (j.artifact.url.empty())
    {
        dr.request = m_source->downloadRequest(*j.release.asset(j.artifact.asset));
    }
    else
    {
        // pinned to the vendor: a plain request, never the update source's credentials, and no hop off the allowed
        // hosts
        dr.request.url = j.artifact.url;
        dr.request.setHeader("User-Agent", "updraft-agent");
        dr.request.timeoutMs = 30000;
        dr.allowedHosts = j.hosts;
    }

    dr.destPath = j.pkgPath;
    dr.expectedSize = j.artifact.size;
    dr.expectedSha256 = j.artifact.sha256;
    progress(j, "download", 0,
             "Downloading " + (j.artifact.url.empty() ? j.artifact.asset : downloadName(j.artifact.url)));
    j.downloadId = m_downloads.enqueue(dr);
}

// The .part file of a download from the source is kept, for a resume or the next try.
void AgentEngine::stopDownload(Job& j)
{
    if (j.nearby)
    {
        m_nearby->cancel();
    }
    else
    {
        m_downloads.cancel(j.downloadId);
    }
}

void AgentEngine::startNearby()
{
    if (!m_config.nearby.from.empty())
    {
        NearbyFetch::Events events;

        events.progress = [this](const DownloadProgress& p)
        {
            if (!m_job || !m_job->nearby)
            {
                return;
            }

            progress(
                *m_job, "download", p.total > 0 ? double(p.received) / double(p.total) : 0,
                "Downloading " + m_job->artifact.asset + " from a machine nearby",
                base::Json().set("bytes", double(p.received)).set("total", double(p.total)).set("rate", p.bytesPerSec));
        };

        events.done = [this](const std::string& peer)
        {
            if (!m_job || !m_job->nearby)
            {
                return;
            }

            log("info", m_job->spec.product, "package downloaded from " + peer);
            phasePreflight(*m_job);
        };

        events.gaveUp = [this](const std::string& why)
        {
            if (!m_job || !m_job->nearby)
            {
                return;
            }

            log("info", m_job->spec.product, "not from a machine nearby (" + why + ")");
            downloadFromSource(*m_job);
        };

        const auto authorize = [this](const std::string& path)
        {
            const auto resources = [this](std::string_view text)
            {
                return m_identity->sign(DocumentKind::Nearby, text);
            };

            return NearbyPass::header(m_identity->certificate(), path, base::Time::now(), resources);
        };

        m_nearby =
            std::make_unique<NearbyFetch>(*m_http, *m_scheduler, m_config.nearby.from, authorize, std::move(events));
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
    m_nearbyServer->start(packageCache().files());
}

void AgentEngine::shareWithFleet()
{
    if (m_nearbyServer && m_trust->trust().file())
    {
        m_nearbyServer->believe(*m_trust->trust().file());
    }
}

void AgentEngine::phasePreflight(Job& job)
{
    if (m_nearbyServer && !job.artifact.external())
    {
        m_nearbyServer->offer(job.artifact.sha256, job.pkgPath);
    }

    job.phase = "preflight";
    progress(job, "preflight", 0, "Checking disk space");

    const std::int64_t free = base::Fs::freeBytes(m_config.stateDir);

    // a vendor installer is run in place, not unpacked; the application on a disk image is copied out of it, and takes
    // more room there
    const int copies = !job.artifact.external() ? 3 : job.artifact.installer->type == InstallerSpec::Type::Dmg ? 4 : 2;
    const std::int64_t needed = job.artifact.size * copies;
    if (free >= 0 && free < needed)
    {
        failJob("preflight", "not enough disk space (" + std::to_string(free >> 20) + " MiB free, " +
                                 std::to_string(needed >> 20) + " MiB needed)");
        return;
    }

    if (const Gate gate = preflightGate(job); !gate.reason.empty())
    {
        holdReady(job, gate.reason, gate.until);
        return;
    }

    phaseInstall(job);
}

AgentEngine::Gate AgentEngine::preflightGate(const Job& job) const
{
    const ProductConfig* product = productConfig(job.spec.product);
    if (!job.spec.automatic || job.spec.approved || job.spec.kind == "rollback" || (product && product->self))
    {
        return {};
    }

    if (!job.spec.prestage.empty())
    {
        return { job.spec.prestage, {} }; // fetched ahead of time: it is not this machine's target yet
    }

    PendingRelease release = pending(job.spec.product);

    if (release.version() != job.spec.version)
    {
        release = {};
    }

    return installGate(job.spec.product, release);
}

std::string AgentEngine::installMode(const std::string& from, const Version& target)
{
    if (from.empty())
    {
        return "install";
    }

    const auto cur = Version::parse(from);

    if (cur && target < *cur)
    {
        return "downgrade";
    }

    return cur && *cur == target ? "repair" : "upgrade";
}

void AgentEngine::phaseInstall(Job& j)
{
    j.phase = "install";
    progress(j, "install", 0, "Installing " + j.spec.product + " " + j.spec.version);

    const ProductConfig* pc = productConfig(j.spec.product);
    const std::string mode = installMode(j.from, j.target);

    if (const auto open = openPart(j.spec.product))
    {
        onApplicationOpen(j.id, *open);
        return;
    }

    if (j.artifact.external())
    {
        phaseExternal(j);
        return;
    }

    if (!pc)
    {
        failJob("install", j.spec.product + " is no longer one of this machine's products");
        return;
    }

    if (pc->self)
    {
        if (platformFor(j.spec.product) != m_config.platform && OwnPackage::isDeb(m_config))
        {
            phaseWayBack(j, mode);
            return;
        }

        handOffSelfUpdate(j, mode);
        return;
    }

    if (const OwnParts::Part* part = OwnParts::find(j.spec.product); part && part->staysUp)
    {
        j.serviceRan = OpenPrograms::under(pc->installDir);
    }

    // everything the worker needs is copied: it never touches the engine except through postToJob
    InstallWork installWork
    {
        j.id,
        j.pkgPath,
        j.artifact.sha256,
        j.from,
        pc->installDir,
        dbPath(),
        m_config.stateDir,
        mode,
        m_config,
        &j.cancel,
        &j.pause
    };

    auto work = [this, installWork]
    {
        const uds::RunResult result = runInstall(installWork);

        auto path = [this, id = installWork.id, result]
        {
            onInstallDone(id, result);
        };

        m_scheduler->post(std::move(path));
    };

    j.thread = std::thread(std::move(work));
}

// From the worker thread: run `f` on the engine's thread if job `id` is still the current one.
void AgentEngine::postToJob(int id, std::function<void(Job&)> f)
{
    auto path = [this, id, f = std::move(f)]
    {
        if (m_job && m_job->id == id)
        {
            f(*m_job);
        }
    };

    m_scheduler->post(std::move(path));
}

// Runs on the install worker. A database connection is not thread-safe: the worker opens its own.
uds::RunResult AgentEngine::runInstall(const InstallWork& work)
{
    uds::RunResult result;
    StateDb db;

    if (!db.open(work.dbFile))
    {
        result.error = "cannot open the state database: " + db.lastError();
        return result;
    }

    uds::StateJournalSink sink(&db, work.id);
    setup::SetupOptions options;
    options.package = work.pkg;
    options.trustedSha256 = work.sha; // from the signed manifest: stands in for a package signature
    options.root = base::Crypto::toBase64(work.cfg.rootCertificate); // an activation server has to be of this fleet
    options.instDir = work.instDir;
    options.silent = true;
    options.systemOverride = work.cfg.system;
    options.allowForeignTarget = work.cfg.allowForeignTarget;
    setup::SetupSession session(options);

    auto loadProgress = [this, id = work.id](double fraction, const std::string& stage)
    {
        postPreparing(id, fraction, stage);
    };

    session.setLoadProgress(std::move(loadProgress));

    if (!session.load(&result.error))
    {
        return result;
    }

    session.setJournal(&sink, uds::Journal::backupDirFor(work.stateDir, work.id));
    session.setMode(work.mode, work.from);

    WorkerHost host;
    host.cancelFlag = work.cancel;
    host.pauseFlag = work.pause;

    connectHost(host, work.id);
    result = session.install(&host);

    // for good only once the job says so: the result comes after this
    if (result.ok)
    {
        auto keepProgram = [dir = session.installDir(), program = session.recordedProgram()](Job& job)
        {
            job.installedIn = dir;
            job.program = program;
        };

        postToJob(work.id, std::move(keepProgram));
    }

    return result;
}

void AgentEngine::connectHost(WorkerHost& host, int id)
{
    host.onHold = [this, id](bool holding)
    {
        auto showHolding = [this, holding](Job& job)
        {
            onInstallHolding(job, holding);
        };

        postToJob(id, std::move(showHolding));
    };

    host.onProgress = [this, id](int index, int count, const std::string& text)
    {
        postOperation(id, index, count, text);
    };

    host.onStep = [this, id](std::int64_t done, std::int64_t total, const std::string& item)
    {
        postStep(id, done, total, item);
    };

    host.onDetail = [this, id](const std::string& line)
    {
        auto showLine = [this, line](Job& job)
        {
            jobLine(job, line);
        };

        postToJob(id, std::move(showLine));
    };
}

// preparing the package (copy, hash, unpack) is the first 30% of the install phase, the script the rest
void AgentEngine::postPreparing(int id, double fraction, const std::string& stage)
{
    auto showPreparing = [this, fraction, stage](Job& job)
    {
        progress(job, "install", kPrepareShare * fraction, stage, base::Json().set("stage", stage));
    };

    postToJob(id, std::move(showPreparing));
}

void AgentEngine::postOperation(int id, int index, int count, const std::string& text)
{
    auto showOperation = [this, index, count, text](Job& job)
    {
        job.ops.op(index, count, text);
        progress(job, "install", kPrepareShare + (1 - kPrepareShare) * job.ops.fraction(), text,
                 base::Json().set("opIndex", index).set("opCount", count));
    };

    postToJob(id, std::move(showOperation));
}

void AgentEngine::postStep(int id, std::int64_t done, std::int64_t total, const std::string& item)
{
    auto showStep = [this, done, total, item](Job& job)
    {
        job.ops.step(done, total, item);
        progress(job, "install", kPrepareShare + (1 - kPrepareShare) * job.ops.fraction(), job.ops.detail(),
                 base::Json()
                     .set("opIndex", job.ops.index())
                     .set("opCount", job.ops.count())
                     .set("item", item)
                     .set("bytes", double(done))
                     .set("total", double(total)));
    };

    postToJob(id, std::move(showStep));
}

// What was installed by a vendor installer, kept so a rollback knows how to remove it.
// What a vendor installer put on this machine: {version, installer, sha256, size, file}; empty when none.
base::Json AgentEngine::vendorRecord(const std::string& product) const
{
    base::Json::ParseOptions opt;
    opt.refuseDuplicateKeys = false; // as QJsonDocument read it: the last one wins
    const auto parsed = base::Json::parse(m_db.setting("external." + product), nullptr, opt);

    return parsed && parsed->isObject() ? *parsed : base::Json();
}

// Empty when `product` can be rolled back: it was not installed by a vendor installer, or its manifest says how to
// remove it.
std::string AgentEngine::vendorRollbackRefusal(const std::string& product) const
{
    const base::Json rec = vendorRecord(product);

    if (rec.size() == 0)
    {
        return {};
    }

    const auto spec = InstallerSpec::fromJson(rec["installer"]);

    if (spec && spec->type == InstallerSpec::Type::Dmg)
    {
        return {}; // the older image takes its place
    }

    if (!spec || !spec->uninstall)
    {
        return product + " " + rec["version"].asString() +
               " was installed by a vendor installer whose manifest gives no way to uninstall it, so "
               "Updraft cannot roll it back; remove it by hand and install the older version";
    }

    if (spec->attended)
    {
        return "attended installers are removed by hand";
    }

    return {};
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

// Runs the vendor's installer from the verified cache copy on a worker thread. It cannot be rolled back from here, so a
// failure is reported as a failure; the success path is shared with packages (record the version, health check,
// report).
void AgentEngine::phaseExternal(Job& job)
{
    if (job.artifact.installer->attended)
    {
        holdReady(job, "attended", {});
        return;
    }

    job.phase = "install";
    progress(job, "install", 0, "Running the " + InstallerSpec::typeName(job.artifact.installer->type) + " installer");

    ExternalWork work;
    work.id = job.id;
    work.product = job.spec.product;
    work.spec = *job.artifact.installer;
    work.file = job.pkgPath;
    work.sha = job.artifact.sha256;
    work.size = job.artifact.size;
    work.os = m_config.platform.substr(0, m_config.platform.find('-'));
    work.cancel = &job.cancel;
    work.old = job.spec.kind == "rollback" ? vendorRecord(job.spec.product) : base::Json();

    if (work.old["installer"]["type"].asString() == "dmg")
    {
        if (work.spec.type != InstallerSpec::Type::Dmg)
        {
            failJob("install", "remove the application by hand first: the older version does not come on a disk image");
            return;
        }

        work.old = {}; // it is replaced, not removed
    }

    work.apps = applicationsFor(job.spec.product);

    auto install = [this, work = std::move(work)]
    {
        const ExternalResult external = runExternal(work);

        auto report = [this, id = work.id, product = work.product, external]
        {
            onExternalDone(id, product, external);
        };

        m_scheduler->post(std::move(report));
    };

    job.thread = std::thread(std::move(install));
}

// Runs on the install worker.
ExternalResult AgentEngine::runExternal(const ExternalWork& work)
{
    ExternalInstaller::Host host;
    host.cancel = work.cancel;
    host.apps = work.apps;

    host.line = [this, id = work.id](const std::string& line)
    {
        auto showLine = [this, line](Job& job)
        {
            jobLine(job, line);
        };

        postToJob(id, std::move(showLine));
    };

    ExternalResult external;

    if (work.old.size() > 0)
    {
        external = removeVendorInstall(work.old, work.os, host);
    }

    const bool removed = external.ok;

    if (work.old.size() == 0 || external.ok)
    {
        external = ExternalInstaller::run(work.spec, work.file, work.sha, work.size, work.os, host);
    }

    external.uninstalled = removed;

    // multi-gigabyte installers do not stay in the cache once they have done their job, unless the uninstaller
    // needs the file
    if (external.ok && !ExternalInstaller::staysCached(work.spec))
    {
        base::Fs::remove(work.file);
    }

    return external;
}

void AgentEngine::onExternalDone(int id, const std::string& product, const ExternalResult& external)
{
    if (!external.inUse.empty())
    {
        onApplicationOpen(id, external);
        return;
    }

    if (m_job && m_job->id == id)
    {
        m_job->application = external.application;
        m_job->identifier = external.identifier;
    }

    if (external.uninstalled)
    {
        forgetVendorInstall(product);
    }

    if (external.rebootRequired && m_job && m_job->id == id)
    {
        log("warn", m_job->spec.product,
            "the installer asks for a restart (exit code " + std::to_string(external.exitCode) + ")");
    }

    uds::RunResult result;
    result.ok = external.ok;
    result.error = external.error;

    onInstallDone(id, result);
}

// Where the application on a disk image goes: the product's install_dir, else the applications folder of the machine
// or, for a per-user agent, of the user.
ExternalInstaller::Applications AgentEngine::applicationsFor(const std::string& product) const
{
    ExternalInstaller::Applications applications;
    const ProductConfig* pc = productConfig(product);
    applications.folder = pc && !pc->installDir.empty()     ? pc->installDir
                          : m_config.scope == Scope::System ? std::string("/Applications")
                                                            : m_config.system.home + "/Applications";
    applications.area = m_config.stateDir + "/applications/" + product;
    applications.keepReplaced = vendorRecord(product).size() == 0; // what this agent installed can be installed again

    return applications;
}

// An application is never replaced while it is open. An update waits until it is closed; going back is asked for or
// urgent and says so instead, and is tried again at the next check when the policy wants it.
void AgentEngine::onApplicationOpen(int jobId, const ExternalResult& r)
{
    if (!m_job || m_job->id != jobId)
    {
        return;
    }

    Job& job = *m_job;

    job.joinWorker();

    const auto target = m_lastResolution.find(job.spec.product);
    const bool wanted = target != m_lastResolution.end() && target->second.target &&
                        target->second.target->toString() == job.spec.version;
    if (job.spec.kind != "rollback" && wanted)
    {
        job.openApp = r.inUse;
        holdReady(job, "in-use", {});
        return;
    }

    const std::string product = job.spec.product;

    failJob("install", r.error + "; close it and try again");
    m_failedTarget.erase(product);
}

// Runs the uninstall recorded when `old` was installed (the signed manifest of that release, checked again by the
// parser).
ExternalResult AgentEngine::removeVendorInstall(const base::Json& old, const std::string& os,
                                                const ExternalInstaller::Host& host)
{
    ExternalResult res;
    std::string why;
    const auto spec = InstallerSpec::fromJson(old["installer"], &why);

    if (!spec)
    {
        res.error = "the recorded installer description is invalid: " + why;
        return res;
    }

    const std::string& file = old["file"].asString();

    res = ExternalInstaller::uninstall(*spec, file, old["sha256"].asString(), std::int64_t(old["size"].asNumber()), os,
                                       host);

    if (!res.ok)
    {
        res.error = "could not uninstall " + old["version"].asString() + ": " + res.error;
    }
    else if (!file.empty())
    {
        base::Fs::remove(file);
    }

    return res;
}

// The vendor install is gone: nothing is installed until the older one succeeds.
void AgentEngine::forgetVendorInstall(const std::string& product)
{
    if (product.empty())
    {
        return;
    }

    m_db.setSetting("external." + product, {});
    m_db.setSetting("delivery." + product, {});

    ProductRecord rec = productRecord(product);

    m_db.setSetting(Removal::hadKey(product), rec.installedVersion);
    rec.installedVersion.clear();
    m_db.upsertProduct(rec);
    record("info", product, "the installed version was removed by its uninstaller");
}

void AgentEngine::onInstallDone(int jobId, const uds::RunResult& r)
{
    if (!m_job || m_job->id != jobId)
    {
        return;
    }

    Job& job = *m_job;

    job.joinWorker();

    if (!r.ok)
    {
        finishJob(false, r.rolledBack || r.cancelled ? "rolledback" : "failed",
                  r.cancelled ? std::string("cancelled") : r.error + (r.rolledBack ? " (changes rolled back)" : ""));
        return;
    }

    const InstallLog oldLog = job.from.empty() ? InstallLog() : InstallLogs::read(m_db, job.spec.product, job.from);

    InstallLogs::replace(m_db, job.spec.product, job.spec.version, r.installLog);

    if (!job.from.empty() && job.from != job.spec.version && !job.artifact.external())
    {
        // a vendor installer keeps no log of its files here
        m_selfUpdate->removeStaleFiles(job.spec.product, oldLog, r.installLog);
        m_db.clearInstallLog(job.spec.product, job.from);
    }

    if (!oldLog.empty() && !job.artifact.external())
    {
        InstallLogs::replace(m_db, job.spec.product, job.spec.version, InstallLogs::withEarlier(oldLog, r.installLog));
    }

    ProductRecord rec = productRecord(job.spec.product);

    if (job.from != job.spec.version)
    {
        rec.previousVersion = job.from;
    }

    rec.installedVersion = job.spec.version;
    rec.state = "idle";
    m_db.upsertProduct(rec);

    // Whether this version may later be undone without consent comes from its own signed manifest; unknown = no.
    const bool undo =
        job.manifest.product == job.spec.product && job.manifest.version == job.target && job.manifest.undoAllowed &&
        (!job.artifact.external() || job.artifact.installer->uninstall ||
         job.artifact.installer->type ==
             InstallerSpec::Type::
                 // a vendor install can be undone only if its manifest says how to remove it, or it is one application
             Dmg);

    m_db.setSetting("undo.allowed." + job.spec.product, undo ? "1" : "0");
    m_db.setSetting("delivery." + job.spec.product, job.artifact.external() ? "vendor" : "");
    m_db.setSetting("dir." + job.spec.product, job.installedIn);
    m_db.setSetting(Removal::scriptKey(job.spec.product), job.program);
    m_db.setSetting("external." + job.spec.product,
                    job.artifact.external() ? vendorRecordFor(job).dump() : std::string());

    for (const std::string& w : r.warnings)
    {
        log("warn", job.spec.product, w);
    }

    phaseHealthCheck(job);
}

void AgentEngine::phaseHealthCheck(Job& j)
{
    const ProductConfig* pc = productConfig(j.spec.product);

    // Rollbacks are the escape hatch: they are never health-gated (that could flap between two versions).
    if ((pc->healthCheck.empty() && !j.serviceRan) || j.spec.kind == "rollback")
    {
        finishJob(true, "succeeded", {});
        return;
    }

    j.phase = "health";
    progress(j, "health", 0, "Running health check");

    const int id = j.id;
    const std::vector<std::string> cmd = pc->healthCheck;
    const int timeoutMs = pc->healthCheckTimeoutMs;

    // The install worker is done (joined in onInstallDone): the health check gets the job's thread.
    j.joinWorker();

    if (j.serviceRan)
    {
        auto watchService = [this, id, folder = pc->installDir, stop = &j.stopHealth]
        {
            const std::string why = staysUp(folder, *stop);
            if (!*stop)
            {
                auto onProbeResult = [this, why](Job& jj)
                {
                    onHealthDone(jj, why.empty(), why);
                };

                postToJob(id, std::move(onProbeResult));
            }
        };

        j.thread = std::thread(std::move(watchService));
        return;
    }

    auto runCheck = [this, id, cmd, timeoutMs, stop = &j.stopHealth]
    {
        probeHealth(id, cmd, timeoutMs, *stop);
    };

    j.thread = std::thread(std::move(runCheck));
}

void AgentEngine::probeHealth(int id, const std::vector<std::string>& cmd, int timeoutMs, const std::atomic<bool>& stop)
{
    base::Process::Options options;
    options.timeoutMs = timeoutMs;
    options.discardOutput = true;

    options.cancelled = [&stop]
    {
        return stop.load();
    };

    const auto result = base::Process::run(cmd.front(), std::vector<std::string>(cmd.begin() + 1, cmd.end()), options);

    if (result.cancelled)
    {
        return; // the engine is going away
    }

    const std::string why = !result.started   ? std::string("could not start")
                            : result.timedOut ? "did not finish in " + std::to_string(timeoutMs / 1000) + " s"
                            : result.crashed  ? std::string("crashed")
                                              : "exit " + std::to_string(result.exitCode);
    const bool ok = result.ok();

    auto onScriptResult = [this, ok, why](Job& jj)
    {
        onHealthDone(jj, ok, why);
    };

    postToJob(id, std::move(onScriptResult));
}

void AgentEngine::onHealthDone(Job& j, bool ok, const std::string& why)
{
    if (ok)
    {
        finishJob(true, "succeeded", {});
        return;
    }

    const std::string from = j.from;
    const std::string to = j.spec.version;
    const std::string product = j.spec.product;

    finishJob(false, "failed", "health check failed (" + why + ")");

    // Automatic rollback to the previous version, from the package cache when possible.
    if (from.empty())
    {
        return;
    }

    record("warn", product, "rolling back to " + from + " after a failed health check");

    std::string err;

    m_failedTarget[product] = to; // the next check would only put it there again

    if (OwnParts::find(product))
    {
        m_db.setSetting("self.bad." + product, to); // nor after a restart
    }

    Spec back
    {
        product,
        from,
        "rollback",
        true
    };

    back.undoes = to;
    enqueue(back, &err);
}

void AgentEngine::finishJob(bool ok, const std::string& state, const std::string& error)
{
    if (!m_job)
    {
        return;
    }

    Job& job = *m_job;

    m_pauseUntil.erase(leaseKey({ job.spec.logId, 0 }));
    m_pauseUntil.erase(leaseKey({ {}, job.id }));
    m_db.updateJob(job.id, state, ok ? std::string("done") : job.phase, ok ? 1.0 : 0.0, error);

    if (ok)
    {
        settleSucceeded(job);
    }
    else
    {
        settleFailed(job);
    }

    const std::string product = job.spec.product;
    const bool uninstall = job.spec.kind == "uninstall";

    tellFinished(job, ok, state, error);
    job.joinWorker();

    const bool again = ok && job.spec.automatic && job.spec.kind != "rollback" && job.spec.prestage.empty();

    jobGone();

    if (!ok)
    {
        forgetFailedChoice(product);
    }

    if (ok)
    {
        m_softwareFailed.erase(product);
    }
    else if (state == "failed" || state == "rolledback")
    {
        softwareFailed(product, uninstall ? "remove" : "install");
    }

    softwareChanged();
    emitEvent("stateChanged", status());

    // A successful install may free this machine to fetch what was announced for later (the next version, the target
    // it was outside the rollout for). Only an automatic install looks again: a manual one or a rollback is the user's
    // or the health check's decision, and failures never loop.
    dropUnwanted();

    if (again && m_queue.empty())
    {
        reevaluate();
    }

    maybeQueueState();
    pump();

    if (!busy())
    {
        notifyIdle();
    }
}

void AgentEngine::settleSucceeded(const Job& job)
{
    // what was waiting for approval is settled once that version (or a newer one) is installed
    const PendingRelease release = pending(job.spec.product);
    const auto waiting = Version::parse(release.version());
    if (!release.empty() && (!waiting || !(job.target < *waiting)))
    {
        setPending(job.spec.product, {});
    }

    m_db.clearJournal(job.id);
    base::Fs::removeTree(uds::Journal::backupDirFor(m_config.stateDir, job.id));
    pruneCache(job.spec.product);
}

void AgentEngine::settleFailed(const Job& job)
{
    ProductRecord rec = productRecord(job.spec.product);
    rec.state = "idle";

    m_db.upsertProduct(rec);

    if (job.spec.automatic)
    {
        m_failedTarget[job.spec.product] = job.spec.version;
    }

    if (job.unvouched)
    {
        m_unvouched[job.spec.product] = m_trust->trust().serial();
    }
    else
    {
        m_unvouched.erase(job.spec.product);
    }
}

void AgentEngine::tellFinished(Job& job, bool ok, const std::string& state, const std::string& error)
{
    const double seconds = job.clock.elapsedMs() / 1000.0;

    queueReport(job, state, error);

    const std::string took = base::ProgressText::duration(seconds);

    record(ok ? "info" : "error", job.spec.product,
           ok ? job.spec.kind + " to " + job.spec.version + " succeeded in " + took
              : job.spec.kind + " to " + job.spec.version + " " + state + " after " + took + ": " + error);
    emitEvent("jobFinished", jobFinishedEvent(job, ok, state, error, seconds));
    endInstallLog(job, ok ? "succeeded" : state);
}

void AgentEngine::failJob(const std::string& phase, const std::string& error)
{
    if (!m_job)
    {
        return;
    }

    finishJob(false, "failed", phase + ": " + error);
}

// One record per finished job. Only what a fleet view needs: no user names, paths, host names or IP addresses, and
// no error text (it can contain paths), only the phase that failed. The machine is a hash of the root's key and the
// machine id, so two fleets cannot match up their machines.
void AgentEngine::queueReport(const Job& j, const std::string& outcome, const std::string& error)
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

// A snapshot of this machine, not an event: per product what is installed and what is downloaded and waiting (and until
// when). It is only sent when it differs from the last one, or after a day. Same privacy rules as job reports; the host
// groups are the admin's own labels for rings and are what lets a fleet view roll machines up.
std::string AgentEngine::machineHash() const
{
    return m_trust->machineHash();
}

bool AgentEngine::postureReady(base::TimePoint now)
{
    if (!m_config.report.posture)
    {
        return true;
    }

    if (!m_posture)
    {
        const auto onPostureRead = [this]
        {
            maybeQueueTelemetry();
        };

        m_posture = std::make_unique<PostureRunner>(*m_scheduler, onPostureRead, m_postureCollect);
    }

    return m_posture->refresh(now);
}

void AgentEngine::maybeQueueTelemetry()
{
    if (m_config.report.url.empty() || !(m_config.report.telemetry || m_config.report.posture))
    {
        return;
    }

    const base::TimePoint now = base::Time::now();

    const auto last = StoredValues::time(m_db.setting("telemetry.report.ts"));
    const int everyMinutes = std::min(60, std::max(1, m_config.checkIntervalMinutes));
    if (last && now - *last < std::chrono::minutes(everyMinutes))
    {
        return;
    }

    if (!postureReady(now))
    {
        return; // it calls this again when it is done
    }

    TelemetryCollector::Inputs in;

    if (m_posture)
    {
        in.posture = m_posture->facts(now);
    }

    if (m_posture && OsUpdates::here() == OsUpdates::Os::Windows)
    {
        (m_packages ? m_packages->holds() : UpdateHolds()).addFacts(&in.posture);
    }

    in.uptimeSeconds = std::chrono::duration_cast<std::chrono::seconds>(now - m_startedAt).count();
    in.queuedReports = m_db.pendingReportCount();

    const base::SystemStats::CpuTimes cpu = base::SystemStats::cpuTimes();

    in.cpuPercent = base::SystemStats::cpuPercent(m_cpuAtLastReport, cpu);
    m_cpuAtLastReport = cpu;
    in.machineHash = machineHash();

    for (const auto& [name, id] : m_catalogue->systemNames(systemManager(), m_now()))
    {
        in.packages.push_back(name);
    }

    in.agentVersion = OwnUpdate::running().toString();

    if (m_vms)
    {
        in.vms = m_vms->owned();
        in.otherVms = m_vms->others();
        m_vms->look(); // for the next report
    }

    base::Json collected = TelemetryCollector::collect(m_config, in);

    collected.set("ts", StoredValues::timeText(now));
    m_db.setSetting("telemetry.report.ts", StoredValues::timeText(now));
    queueRecord(collected);
}

void AgentEngine::maybeQueueDisks()
{
    constexpr std::chrono::minutes kEvery{ 60 };
    const std::string sent = "disks.report.ts";
    const auto last = StoredValues::time(m_db.setting(sent));

    if (m_config.report.url.empty() || (!m_config.report.disks && !last))
    {
        return;
    }

    const base::TimePoint now = base::Time::now();
    base::Json json = base::Json().set("type", "disks").set("machine", machineHash());

    if (m_config.report.disks)
    {
        if (last && now >= *last &&
            now - *last < std::chrono::minutes(std::min(60, std::max(1, m_config.checkIntervalMinutes))))
        {
            return;
        }

        if (!m_disks)
        {
            const auto onDisksRead = [this]
            {
                maybeQueueDisks();
            };

            m_disks = std::make_unique<BackgroundFact<DiskReport>>(*m_scheduler, kEvery, onDisksRead, m_diskCollect);
        }

        if (!m_disks->refresh(now))
        {
            return; // it calls this again when it is done
        }

        m_disksBefore = DiskCollector::keepAsleep(*m_disks->last(), m_disksBefore);
        json.set("report", m_disksBefore.toJson());
    }

    m_db.setSetting(sent, m_config.report.disks ? StoredValues::timeText(now) : std::string());
    queueRecord(json);
}

SystemReport::States AgentEngine::systemStates() const
{
    const bool kept = m_system && m_system->wished().apply != SystemItems::Apply::Off && m_system->last();

    return kept ? m_system->last()->states : SystemReport::States{};
}

// When it changed, when something was put back, and once a day. Once more, without a report, when none of it is kept
// any longer.
void AgentEngine::maybeQueueSystem()
{
    const std::string kSent = "system.report.ts";
    const std::string kSig = "system.report.sig";
    const auto last = StoredValues::time(m_db.setting(kSent));
    const bool on = m_config.systemItems.apply != SystemItems::Apply::Off;

    if (m_config.report.url.empty() || (!on && !last))
    {
        return;
    }

    if (on && (!m_system || !m_system->last()))
    {
        return; // systemLooked() comes back here
    }

    const base::TimePoint now = base::Time::now();
    const SystemReport report{ base::Time::toIso(now), systemStates(), m_systemEvents };
    const std::string sig =
        on ? base::Crypto::sha256Hex(m_config.report.url + SystemReport::toJson(report.states).dump()) : std::string();

    if (on && m_systemEvents.empty() && sig == m_db.setting(kSig) && last && now >= *last &&
        now - *last < std::chrono::hours(24))
    {
        return;
    }

    base::Json json = base::Json().set("type", "system").set("machine", machineHash());

    if (on)
    {
        json.set("report", report.toJson());
    }

    m_systemEvents.clear();
    m_db.setSetting(kSig, sig);
    m_db.setSetting(kSent, on ? StoredValues::timeText(now) : std::string());
    queueRecord(json);
}

// When it changed and once a day. After the owner turned it off once more, without a report: the server then forgets
// what it had.
void AgentEngine::maybeQueueAccounts()
{
    constexpr std::chrono::minutes kEvery{ 60 };
    const std::string kSent = "accounts.report.ts";
    const std::string kSig = "accounts.report.sig";
    const auto last = StoredValues::time(m_db.setting(kSent));

    if (m_config.report.url.empty() || (!m_config.report.accounts && !last))
    {
        return;
    }

    const base::TimePoint now = base::Time::now();
    base::Json json = base::Json().set("type", "accounts").set("machine", machineHash());

    if (m_config.report.accounts)
    {
        if (!m_accounts)
        {
            const auto onAccountsRead = [this]
            {
                maybeQueueAccounts();
            };

            const auto readAccounts = [this](const auto& cancelled)
            {
                return m_accountSystem(cancelled)->read();
            };

            m_accounts =
                std::make_unique<BackgroundFact<AccountReport>>(*m_scheduler, kEvery, onAccountsRead, readAccounts);
        }

        if (!m_accounts->refresh(now))
        {
            return; // it calls this again when it is done
        }

        json.set("report", m_accounts->last()->toJson());
    }

    const std::string sig = base::Crypto::sha256Hex(m_config.report.url + json.dump());

    if (m_config.report.accounts && sig == m_db.setting(kSig) && last && now >= *last &&
        now - *last < std::chrono::hours(24))
    {
        return;
    }

    m_db.setSetting(kSig, sig);
    m_db.setSetting(kSent, m_config.report.accounts ? StoredValues::timeText(now) : std::string());
    queueRecord(json);
}

// How this machine can be woken (report.wake): when that changed and once a day; once more, empty, after the owner
// turned it off.
void AgentEngine::maybeQueueWake()
{
    const std::string& network = m_config.report.wakeNetwork;
    const std::string before = m_db.setting("wake.report.sig");

    if (m_config.report.url.empty() || (network.empty() && before.empty()))
    {
        return;
    }

    base::Json macs = base::Json::Array{};

    if (!network.empty())
    {
        for (const NetworkCard& c : NetworkCard::all())
        {
            macs.push(c.mac);
        }
    }

    const base::Json json = base::Json()
                                .set("type", "machine_wake")
                                .set("machine", machineHash())
                                .set("network", network)
                                .set("macs", std::move(macs))
                                .set("send", m_config.wakeSend);
    const std::string sig =
        network.empty() ? std::string() : base::Crypto::sha256Hex(m_config.report.url + json.dump());
    const base::TimePoint now = base::Time::now();

    const auto last = StoredValues::time(m_db.setting("wake.report.ts"));
    if (sig == before && last && now - *last < std::chrono::hours(24))
    {
        return;
    }

    m_db.setSetting("wake.report.sig", sig);
    m_db.setSetting("wake.report.ts", StoredValues::timeText(now));
    queueRecord(json);
}

// Which trust file this machine has, when that changed and once a day: an old certificate is dropped only when all
// machines are past it.
void AgentEngine::maybeQueueTrust()
{
    if (m_config.report.url.empty() || !m_config.report.state)
    {
        return;
    }

    base::Json json = m_trust->report().set("type", "trust").set("machine", machineHash());

    if (const auto serial = m_db.currentPolicySerial())
    {
        json.set("policy", *serial); // the last it accepted
    }

    const std::string sig = base::Crypto::sha256Hex(m_config.report.url + json.dump());
    const base::TimePoint now = base::Time::now();

    const auto last = StoredValues::time(m_db.setting("trust.report.ts"));
    if (sig == m_db.setting("trust.report.sig") && last && now - *last < std::chrono::hours(24))
    {
        return;
    }

    m_db.setSetting("trust.report.sig", sig);
    m_db.setSetting("trust.report.ts", StoredValues::timeText(now));
    queueRecord(json);
}

void AgentEngine::maybeQueueState()
{
    maybeQueueTrust();
    maybeQueueWake();
    maybeQueueTelemetry();
    maybeQueueDisks();
    maybeQueueSystem();
    maybeQueueAccounts();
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
    if (m_job && m_job->spec.logId == commandId)
    {
        return m_job->logStream != nullptr;
    }

    if (!m_config.report.installLogs || m_config.report.url.empty())
    {
        return false;
    }

    const auto hasLogId = [&](const Spec& s)
    {
        return s.logId == commandId;
    };

    return std::ranges::any_of(m_queue, hasLogId);
}

std::string AgentEngine::scriptRefusal(const fleet::Script& script) const
{
    const AgentConfig::Scripts& sc = m_config.scripts;

    if (!sc.enabled)
    {
        return "scripts-off";
    }

    if (std::ranges::find(sc.interpreters, script.interpreter) == sc.interpreters.end())
    {
        return "interpreter";
    }

    if (const std::string why =
            ScriptRunner::missing(script.interpreter, m_config.platform.substr(0, m_config.platform.find('-')));
        !why.empty())
    {
        return why;
    }

    return m_scriptRunning ? "busy" : "";
}

bool AgentEngine::startScript(const fleet::Command& command)
{
    if (!scriptRefusal(command.script).empty())
    {
        return false;
    }

    if (m_scriptThread.joinable())
    {
        m_scriptThread.join(); // the last one has already posted its result
    }

    m_scriptRunning = true;
    m_scriptCancel = false;
    m_scriptPause = false;
    m_scriptId = command.id;

    ScriptRunner::Options options;
    options.os = m_config.platform.substr(0, m_config.platform.find('-'));
    options.maxOutput = std::size_t(m_config.scripts.maxOutputKib) * 1024;
    options.cancel = &m_scriptCancel;
    options.pause = &m_scriptPause;

    m_secrecy->begin(command, m_commandApprovedBy);
    options.chunkBytes =
        SealedOutput::kChunkBytes; // the pieces grow when they are sealed, and must fit what the server takes
    options.maxOutput = std::min(options.maxOutput, std::size_t(SealedOutput::kMaxKib) * 1024);

    options.onPaused = [this, id = command.id](bool paused)
    {
        auto path = [this, id, paused]
        {
            onScriptPaused(id, paused);
        };

        m_scheduler->post(std::move(path));
    };

    options.onChunk = [this, id = command.id](ScriptChunk c)
    {
        auto path = [this, id, c = std::move(c)]
        {
            onScriptChunk(id, c);
        };

        m_scheduler->post(std::move(path));
    };

    if (m_config.downloads.enabled)
    {
        options.extraEnv =
        {
            {
                "UPDRAFT_DOWNLOADS",
                m_config.downloads.dir
            }
        }; // where fetched files are
    }

    auto work = [this, options = std::move(options), script = command.script, id = command.id]
    {
        const ScriptResult result = ScriptRunner::run(script, options);

        auto path = [this, id, result]
        {
            onScriptDone(id, result);
        };

        m_scheduler->post(std::move(path));
    };

    m_scriptThread = std::thread(std::move(work));
    record("info", {}, "command " + command.id + ": running a " + command.script.interpreter + " script");
    return true;
}

std::string AgentEngine::fetchRefusal(const fleet::Fetch& fetch) const
{
    if (const std::string why = FileFetcher::refusal(m_config.downloads, fetch); !why.empty())
    {
        return why;
    }

    return m_fetcher && m_fetchQueue.full() ? "busy" : "";
}

bool AgentEngine::startFetch(const fleet::Command& command)
{
    if (!fetchRefusal(command.fetch).empty())
    {
        return false;
    }

    if (m_fetcher)
    {
        queueFetch(command);
        return true;
    }

    record("info", {}, "command " + command.id + ": fetching " + command.fetch.name);
    runFetch(command.id, command.fetch, 0);
    return true;
}

// Behind the fetch that is running: one output line says so, and the numbering goes on from it when its turn comes.
void AgentEngine::queueFetch(const fleet::Command& command)
{
    const std::size_t ahead = m_fetchQueue.size() + 1;

    m_fetchQueue.push({ command.id, command.fetch, 1 });
    saveFetchQueue();
    log("info", {},
        "command " + command.id + ": " + command.fetch.name + " waits behind " + std::to_string(ahead) + " fetch(es)");
    onScriptChunk(command.id,
    {
        1, "out",
        "queued: " + command.fetch.name + " starts after " + std::to_string(ahead) +
            " download(s) ahead of it\n"
    });
}

void AgentEngine::startNextFetch()
{
    if (m_fetcher)
    {
        return;
    }

    std::optional<QueuedFetch> next;

    while ((next = m_fetchQueue.next()))
    {
        const std::string why = FileFetcher::refusal(m_config.downloads, next->fetch);

        if (why.empty())
        {
            break;
        }

        reportFetch(next->command, { "refused", why, "the machine's download settings changed", 0 });
    }

    saveFetchQueue();

    if (!next)
    {
        return;
    }

    log("info", {}, "command " + next->command + ": fetching " + next->fetch.name + " (its turn in the queue)");
    queueCommandResult(next->command, "applied", "started");
    runFetch(next->command, next->fetch, next->seq);
}

void AgentEngine::saveFetchQueue()
{
    m_db.setSetting("fetch.queue", m_fetchQueue.empty() ? std::string() : m_fetchQueue.toJson());
}

// The fetch in progress is kept in a setting (with the last output number), so a restart resumes its .part file and the
// result still reaches the server under the command's id.
void AgentEngine::runFetch(const std::string& commandId, const fleet::Fetch& fetch, std::int64_t lastSeq)
{
    const auto remember = [this, commandId, fetch](std::int64_t seq)
    {
        base::Json json;

        json.set("command", commandId)
            .set("name", fetch.name)
            .set("url", fetch.url)
            .set("sha256", fetch.sha256)
            .set("size", fetch.size)
            .set("seq", seq);
        m_db.setSetting("fetch.active", json.dump());
    };

    remember(lastSeq);

    FileFetcher::Options opt;
    opt.maxBytesPerSec = m_config.maxBytesPerSec;
    opt.maxOutput = std::size_t(m_config.scripts.maxOutputKib) * 1024;
    opt.lastSeq = lastSeq;
    FileFetcher::Host host;

    host.chunk = [this, commandId, remember](const ScriptChunk& c)
    {
        onScriptChunk(commandId, c);
        remember(c.seq);
    };

    host.done = [this, commandId](const FileFetcher::Result& r)
    {
        onFetchDone(commandId, r);
    };

    m_fetcher = std::make_unique<FileFetcher>(*m_http, *m_scheduler, m_config.downloads, opt, std::move(host));
    m_fetchId = commandId;
    m_fetcher->start(fetch);
}

void AgentEngine::onFetchDone(const std::string& commandId, const FileFetcher::Result& result)
{
    m_db.setSetting("fetch.active", {});
    m_fetchId.clear();
    m_pauseUntil.erase(commandId);
    reportFetch(commandId, result);

    // called from inside the fetcher's own events: it goes away once they have returned, and the next one starts
    auto path = [this, done = m_fetcher.get()]
    {
        if (done && m_fetcher.get() != done)
        {
            return;
        }

        m_fetcher.reset();
        startNextFetch();
    };

    m_scheduler->post(std::move(path));
}

void AgentEngine::reportFetch(const std::string& commandId, const FileFetcher::Result& result)
{
    base::Json json;

    json.set("type", "command_result")
        .set("machine", machineHash())
        .set("command", commandId)
        .set("outcome", result.outcome)
        .set("code", result.code)
        .set("final", true);
    record(result.outcome == "applied" ? "info" : "warn", {},
           "command " + commandId + " (fetch): " + result.outcome +
               (result.code.empty() ? "" : " (" + result.code + ")") +
               (result.detail.empty() ? "" : ": " + result.detail));
    queueRecord(json);
}

std::string AgentEngine::packagesRefusal(const fleet::Packages& packages) const
{
    if (!m_config.osPackages.enabled && !m_config.osUpdates.enabled)
    {
        return fleet::Packages::takesKbs(packages.op) ? "os-updates-off" : "packages-off";
    }

    return m_packages ? m_packages->refusal(packages) : "start";
}

bool AgentEngine::startPackages(const fleet::Command& command)
{
    return packagesRefusal(command.packages).empty() && m_packages->start(command.id, command.packages);
}

void AgentEngine::startPackageRunner()
{
    const std::string saved = m_db.setting("packages.queue");
    const std::string holds =
        m_db.setting("updates.holds"); // these are lifted even when the owner has turned everything off
    const bool on = m_config.osPackages.enabled || m_config.osUpdates.enabled || !holds.empty();

    if (!on && m_db.setting(PackageRunner::kPins).empty())
    {
        // turned off since: what was waiting ends here
        abandonPackages(saved);
        return;
    }

    m_packages = std::make_unique<PackageRunner>(*m_scheduler, packageOptions(holds), packageHost());

    if (!on)
    {
        abandonPackages(saved);
    }
    else if (!saved.empty())
    {
        m_packages->resume(saved);
    }

    if (!m_config.osPackages.enabled)
    {
        m_packages->letGo(m_packages->pins());
    }

    if (!on)
    {
        return;
    }

    m_packages->upkeep(base::Time::now());
    installGuestTools();
    m_packageProducts =
        std::make_unique<PackageProducts>(*m_packages, systemProducts(), m_packageDirs, packageProductsHost());
}

void AgentEngine::abandonPackages(const std::string& saved)
{
    if (!saved.empty())
    {
        const auto refuse = [this](const std::string& id)
        {
            reportPackages(id, { "refused", "packages-off", "", {}, 0 });
        };

        PackageRunner::abandon(saved, refuse);
    }

    m_db.setSetting("packages.queue", {});
}

PackageRunner::Options AgentEngine::packageOptions(const std::string& holds)
{
    PackageRunner::Options options;
    options.config = m_config.osPackages;
    options.updates = m_config.osUpdates;
    options.holds = holds;
    options.pins = m_db.setting(PackageRunner::kPins);
    options.dirs = m_packageDirs;

    options.granted = [this](const std::string& name)
    {
        return m_catalogue->systemNames(systemManager(), m_now()).contains(name);
    };

    options.root = PackageRunner::isRoot();
    options.maxOutput = std::size_t(m_config.scripts.maxOutputKib) * 1024;
    return options;
}

PackageRunner::Host AgentEngine::packageHost()
{
    PackageRunner::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& chunk)
    {
        onScriptChunk(id, chunk);
    };

    host.result = [this](const std::string& id, const PackageJob::Result& result)
    {
        reportPackages(id, result);
    };

    host.save = [this](const std::string& state)
    {
        m_db.setSetting("packages.queue", state);
    };

    host.savePins = [this](const std::string& pins)
    {
        m_db.setSetting(PackageRunner::kPins, pins);
    };

    host.saveHolds = [this](const std::string& state)
    {
        m_db.setSetting("updates.holds", state);
    };

    host.log = [this](const std::string& level, const std::string& message)
    {
        record(level, {}, message);
    };

    host.changed = [this](const fleet::Packages& packages, const PackageJob::Result& result)
    {
        systemChanged(packages, result);
    };

    return host;
}

PackageProducts::Host AgentEngine::packageProductsHost()
{
    PackageProducts::Host host;

    host.log = [this](const std::string& level, const std::string& product, const std::string& message)
    {
        record(level, product, message);
    };

    host.setting = [this](const std::string& key)
    {
        return m_db.setting(key);
    };

    host.setSetting = [this](const std::string& key, const std::string& value)
    {
        m_db.setSetting(key, value);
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

    return host;
}

void AgentEngine::reportPackages(const std::string& commandId, const PackageJob::Result& result)
{
    base::Json versions;

    for (const auto& [name, v] : result.versions)
    {
        versions.set(name, v);
    }

    base::Json json;

    json.set("type", "command_result")
        .set("machine", machineHash())
        .set("command", commandId)
        .set("outcome", result.outcome)
        .set("code", result.code)
        .set("final", true)
        .set("versions", versions);

    if (!result.detail.empty())
    {
        record("warn", {}, "command " + commandId + " (packages): " + result.detail);
    }

    queueRecord(json);
}

// guest_tools.auto: in a VM whose tools are not running, the tools for its hypervisor are installed once per start,
// like any other package. The setting is the owner's yes: they need no grant.
void AgentEngine::installGuestTools()
{
    if (!m_config.guestTools.autoInstall || !m_packages)
    {
        return;
    }

    const GuestProbe::Facts facts = GuestProbe::probe();
    const auto hv = fleet::GuestTools::hypervisorFromName(facts.hypervisor);

    if (facts.guestTools != "absent" || !hv)
    {
        return;
    }

    fleet::Packages packages;

    for (const std::string& name : fleet::GuestTools::packages(*hv))
    {
        packages.packages.push_back({ name, {} });
    }

    if (packages.packages.empty())
    {
        return;
    }

    PackageRunner::Extras own;
    own.ownYes = true;

    if (const std::string why = m_packages->refusal(packages, true); !why.empty())
    {
        log("warn", {}, "guest tools for " + facts.hypervisor + " are not running and cannot be installed: " + why);
        return;
    }

    record("info", {}, "guest tools for " + facts.hypervisor + " are not running: installing them");

    auto done = [this, hv = facts.hypervisor](const PackageJob::Result& r)
    {
        record(r.outcome == "applied" ? "info" : "warn", {},
               "guest tools for " + hv + ": " + r.outcome + (r.detail.empty() ? "" : " (" + r.detail + ")"));
    };

    m_packages->submit("guest tools", packages, own, std::move(done));
}

std::string AgentEngine::vmsRefusal(const fleet::Vms& vms) const
{
    if (!m_config.vms.enabled)
    {
        return "vms-off";
    }

    return m_vms ? m_vms->refusal(vms) : "start";
}

bool AgentEngine::startVms(const fleet::Command& command)
{
    return vmsRefusal(command.vms).empty() && m_vms->start(command.id, command.vms);
}

// The iPXE loaders a VM's boot disk may carry: the owner's netboot pins, by architecture, when the file in the
// downloads folder still has the pinned hash.
std::map<std::string, std::string> AgentEngine::bootDiskLoaders() const
{
    std::map<std::string, std::string> out;
    const NetbootConfig& config = m_config.netboot;

    if (!config.enabled)
    {
        return out;
    }

    for (const auto& [arch, pin] : { std::pair{ "arm64", config.ipxeArm64 }, std::pair{ "amd64", config.ipxeEfi } })
    {
        if (pin.empty())
        {
            continue;
        }

        const std::string path = base::Fs::utf8(base::Fs::path(m_config.downloads.dir) / pin.name);
        const auto digest = base::Sha256::file(path);
        if (digest && base::Crypto::toHex(*digest) == pin.sha256)
        {
            out[arch] = path;
        }
    }

    return out;
}

void AgentEngine::startVmRunner()
{
    if (!m_config.vms.enabled)
    {
        m_db.setSetting("vms.running", {});
        return;
    }

    VmRunner::Options options;
    options.config = m_config.vms;
    options.userScope = m_config.scope == Scope::User;
    options.maxOutput = std::size_t(m_config.scripts.maxOutputKib) * 1024;

    const NetbootConfig& config = m_config.netboot;
    if (config.enabled && !config.address.empty())
    {
        options.bootUrl = config.baseUrl() + "/boot.ipxe"; // none yet: a boot helper has still to name the network
    }

    options.ipxeFor = bootDiskLoaders();

    VmRunner::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        onScriptChunk(id, c);
    };

    host.result =
        [this](const std::string& id, const std::string& outcome, const std::string& code, const std::string& detail)
    {
        base::Json json;

        json.set("type", "command_result")
            .set("machine", machineHash())
            .set("command", id)
            .set("outcome", outcome)
            .set("code", code)
            .set("final", true);
        record(outcome == "applied" ? "info" : "warn", {},
               "command " + id + " (vm): " + outcome + (code.empty() ? "" : " (" + code + ")") +
                   (detail.empty() ? "" : ": " + detail));
        queueRecord(json);
        m_db.setSetting("telemetry.report.ts",
                        {}); // the console's list of VMs is out of date: telemetry goes with the next report
        maybeQueueTelemetry();
    };

    host.save = [this](const std::string& registry)
    {
        m_db.setSetting("vms.registry", registry);
    };

    host.running = [this](const std::string& id)
    {
        m_db.setSetting("vms.running", id);
    };

    host.log = [this](const std::string& level, const std::string& message)
    {
        record(level, {}, message);
    };

    m_vms = std::make_unique<VmRunner>(*m_scheduler, std::move(options), std::move(host), m_db.setting("vms.registry"));
    m_vms->resume(m_db.setting("vms.running"));
    m_vms->look();
}

std::string AgentEngine::startDesk(const fleet::Command& command, const std::string& envelope)
{
    return m_desk ? m_desk->start(command, envelope, m_commandApprovedBy) : "desktop-off";
}

void AgentEngine::startDeskBroker()
{
    const bool system = m_config.scope == Scope::System;

    if (const std::string why =
            system ? SessionHelper::prepare(m_config.ipcName, m_config.desktop.enabled && m_config.desktop.unattended)
                   : std::string();
        !why.empty())
    {
        log("warn", {}, "desktop: no session at the sign-in screen: " + why);
    }

    if (!m_config.desktop.enabled)
    {
        return;
    }

    DeskBroker::Options options
    {
        m_config.desktop,
        m_config.report.url,
        machineHash(),
        m_identity.get(),
        m_config.hostGroups,
        [this](const std::string& session)
        {
            return ticketFor(session);
        }
    };

    DeskBroker::Host host;

    host.trust = [this](const fleet::ApprovedBy& by)
    {
        return m_trust->trustFor(by);
    };

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        onScriptChunk(id, c);
    };

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        reportSession(id, outcome, code);
    };

    host.log = [this](const std::string& level, const std::string& message)
    {
        record(level, {}, message);
    };

    host.changed = [this]
    {
        emitEvent("deskChanged", base::Json::Object());
    };

    host.nobody = &ConsoleUser::nobody;

    host.able = [this]
    {
        m_outbox->flushFresh();
    };

    host.window = []
    {
        return !SessionApp::program(base::Process::executableDir()).empty();
    };

    host.openApp = [this]
    {
        return SessionApp::start(m_config.scope, m_config.ipcName);
    };

    if (system)
    {
        // an agent of one person's own has no rights beyond theirs
        host.openHelper = [this](const std::string& pass)
        {
            return SessionHelper::start(m_config.ipcName, pass);
        };

        host.attention = &SessionHelper::pressAttention;
        host.lockScreen = &SessionHelper::lockScreen;
    }

    m_desk = std::make_unique<DeskBroker>(*m_scheduler, std::move(options), std::move(host));
}

// The final result of a command for a live session: how its session went.
void AgentEngine::reportSession(const std::string& id, const std::string& outcome, const std::string& code)
{
    base::Json json;

    json.set("type", "command_result")
        .set("machine", machineHash())
        .set("command", id)
        .set("outcome", outcome)
        .set("code", code)
        .set("final", true);
    queueRecord(json);
}

std::string AgentEngine::startTerminal(const fleet::Command& command)
{
    return m_terminal ? m_terminal->start(command, m_commandApprovedBy) : "terminal-off";
}

void AgentEngine::startTerminalBroker()
{
    if (!m_config.terminal.enabled)
    {
        return;
    }

    TerminalBroker::Options options
    {
        m_config.terminal,
        m_config.report.url,
        machineHash(),
        m_identity.get(),
        [this](const std::string& session)
        {
            return ticketFor(session);
        },
        [this]
        {
            return wantsTwoPeople();
        },
        m_relay
    };

    TerminalBroker::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        onScriptChunk(id, c);
    };

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        reportSession(id, outcome, code);
    };

    host.log = [this](const std::string& level, const std::string& message)
    {
        record(level, {}, message);
    };

    host.notice = [this](const std::string& text)
    {
        emitEvent("sessionNotice", base::Json().set("kind", "terminal").set("text", text));
    };

    m_terminal = std::make_unique<TerminalBroker>(*m_scheduler, std::move(options), std::move(host));
}

bool AgentEngine::wantsTwoPeople() const
{
    return m_trust->trust().file() && !m_trust->trust().file()->twoPersonActions.empty();
}

std::string AgentEngine::startManage(const fleet::Command& command)
{
    return m_manage ? m_manage->start(command, m_commandApprovedBy) : "manage-off";
}

void AgentEngine::startManageBroker()
{
    if (!m_config.manage.enabled)
    {
        return;
    }

    ManageBroker::Options options
    {
        m_config.manage,
        m_config.report.url,
        machineHash(),
        m_identity.get(),
        [this](const std::string& session)
        {
            return ticketFor(session);
        },
        [this]
        {
            return wantsTwoPeople();
        },
        m_relay,
        m_machine
    };

    ManageBroker::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        onScriptChunk(id, c);
    };

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        reportSession(id, outcome, code);
    };

    host.log = [this](const std::string& level, const std::string& message)
    {
        record(level, {}, message);
    };

    host.notice = [this](const std::string& text)
    {
        emitEvent("sessionNotice", base::Json().set("kind", "manage").set("text", text));
    };

    m_manage = std::make_unique<ManageBroker>(*m_scheduler, std::move(options), std::move(host));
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
    if (m_job)
    {
        return "an install";
    }

    if (m_packages && !m_packages->idle())
    {
        return "the package manager";
    }

    if (m_bundles && !m_bundles->idle())
    {
        return "a file collection";
    }

    if (m_vms && !m_vms->idle())
    {
        return "work on a virtual machine";
    }

    return m_scriptRunning ? "a script" : "";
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
        onScriptChunk(id, c);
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
        return m_vms ? m_vms->picture(vm, job) : std::string("vms-off");
    };

    host.result = [this](const std::string& id, const std::string& outcome, const std::string& code)
    {
        record(outcome == "applied" ? "info" : "warn", {},
               "command " + id + " (collect): " + outcome + (code.empty() ? "" : " (" + code + ")"));
        reportSession(id, outcome, code);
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
                reportSession(id, "refused", "restart-off");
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
        onScriptChunk(id, { seq, "out", text });
    };

    host.result =
        [this](const std::string& id, const std::string& outcome, const std::string& code, const std::string& detail)
    {
        record(outcome == "applied" ? "info" : "warn", {},
               "command " + id + " (restart): " + outcome + " (" + code + ")" + (detail.empty() ? "" : ": " + detail));
        reportSession(id, outcome, code);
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
        reportSession(id, "failed", "interrupted");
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
        reportSession(id, o.outcome, o.code);

        if (m_accounts)
        {
            m_accounts->forget();
        }

        maybeQueueAccounts();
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
        if (m_accounts)
        {
            m_accounts->forget();
        }

        maybeQueueAccounts();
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
            reportSession(id, "refused", "messages-off");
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
        reportSession(id, outcome, code);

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

std::string AgentEngine::netbootRefusal(const fleet::Netboot& netboot) const
{
    if (!m_config.netboot.enabled)
    {
        return "netboot-off";
    }

    if (!m_bootServer)
    {
        return "start";
    }

    return m_bootServer->refusal(netboot);
}

bool AgentEngine::startNetboot(const fleet::Command& command)
{
    if (!netbootRefusal(command.netboot).empty())
    {
        return false;
    }

    record("info", {},
           "command " + command.id + ": " + std::to_string(command.netboot.profiles.size()) + " boot profile(s)");
    m_bootServer->setPlan(command.id, command.expires, command.netboot);
    return true;
}

BootServer::Host AgentEngine::bootServerHost()
{
    BootServer::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        onScriptChunk(id, c);
    };

    host.result =
        [this](const std::string& id, const std::string& outcome, const std::string& code, const std::string& detail)
    {
        base::Json json;

        json.set("type", "command_result")
            .set("machine", machineHash())
            .set("command", id)
            .set("outcome", outcome)
            .set("code", code)
            .set("final", true);
        record(outcome == "applied" ? "info" : "warn", {},
               "command " + id + " (netboot): " + outcome + (code.empty() ? "" : " (" + code + ")") +
                   (detail.empty() ? "" : ": " + detail));
        queueRecord(json);
    };

    host.save = [this](const std::string& plan)
    {
        m_db.setSetting("netboot.plan", plan);
    };

    host.log = [this](const std::string& level, const std::string& message)
    {
        log(level, {}, message);
    };

    host.network = [this](const boot_net::BootNetwork& n)
    {
        static_cast<boot_net::BootNetwork&>(m_config.netboot) = n;

        if (m_vms)
        {
            m_vms->setBoot(n.baseUrl() + "/boot.ipxe", bootDiskLoaders());
        }
    };

    return host;
}

// The boot server runs while the owner has it on, with or without a command; a plan it was serving when the agent
// stopped is picked up again (its files are checked again first).
void AgentEngine::startBootServer()
{
    const auto saved = base::Json::parse(m_db.setting("netboot.plan"));
    const bool hasPlan = saved && saved->isObject();

    if (!m_config.netboot.enabled)
    {
        // the owner has since turned it off: the command it was serving ends here
        if (hasPlan)
        {
            finishSavedNetboot(*saved, "refused", "netboot-off");
        }

        return;
    }

    BootServer::Options options;
    options.scope = m_config.scope;
    options.downloadsDir = m_config.downloads.dir;
    options.maxOutput = std::size_t(m_config.scripts.maxOutputKib) * 1024;
    options.reactor = m_reactor;

    m_bootServer = std::make_unique<BootServer>(*m_scheduler, m_config.netboot, options, bootServerHost());
    m_bootServer->start(); // a problem is logged; most are tried again every minute, and a saved plan waits for that

    if (!hasPlan)
    {
        return;
    }

    if (auto plan = NetbootPlan::fromJson(*saved))
    {
        return m_bootServer->resume(std::move(*plan));
    }

    finishSavedNetboot(*saved, "failed", "state");
}

// A saved plan that will not be served: its command gets a final result (never left at "started"), and it is dropped.
void AgentEngine::finishSavedNetboot(const base::Json& saved, const std::string& outcome, const std::string& code)
{
    m_db.setSetting("netboot.plan", {});

    const std::string id = saved["command"].asString();

    if (id.empty())
    {
        return;
    }

    base::Json json;

    json.set("type", "command_result")
        .set("machine", machineHash())
        .set("command", id)
        .set("outcome", outcome)
        .set("code", code)
        .set("final", true);
    record("warn", {}, "command " + id + " (netboot): " + outcome + " (" + code + ")");
    queueRecord(json);
}

void AgentEngine::resumeFetch()
{
    std::vector<std::string> dropped;

    m_fetchQueue = FetchQueue::fromJson(m_db.setting("fetch.queue"), &dropped);

    for (const std::string& id : dropped) // a saved entry that does not read back still ends
    {
        if (!id.empty())
        {
            reportFetch(id, { "failed", "state", "the saved queue entry could not be read", 0 });
        }
    }

    const auto parsed = base::Json::parse(m_db.setting("fetch.active"));

    if (!parsed || !parsed->isObject())
    {
        return startNextFetch();
    }

    fleet::Fetch fetch;
    fetch.name = (*parsed)["name"].asString();
    fetch.url = (*parsed)["url"].asString();
    fetch.sha256 = (*parsed)["sha256"].asString();
    fetch.size = (*parsed)["size"].integer().value_or(0);
    const std::string id = (*parsed)["command"].asString();

    if (!FileFetcher::refusal(m_config.downloads, fetch).empty() || !fleet::Fetch::validName(fetch.name))
    {
        // the owner has since turned it off
        onFetchDone(id,
        {
            "refused", FileFetcher::refusal(m_config.downloads, fetch), "the machine's download settings changed", 0
        });
        return;
    }

    log("info", {}, "command " + id + ": resuming the fetch of " + fetch.name);
    runFetch(id, fetch, (*parsed)["seq"].integer().value_or(0));
}

// Each chunk is its own record and goes out at once, so the console sees the output while the script runs.
void AgentEngine::onScriptChunk(const std::string& commandId, const ScriptChunk& chunk)
{
    base::Json json;

    json.set("type", "command_output")
        .set("machine", machineHash())
        .set("command", commandId)
        .set("seq", chunk.seq)
        .set("stream", chunk.stream)
        .set("data", chunk.data);

    if (m_secrecy->seals(commandId))
    {
        // if it can't be sealed it is lost, never sent in clear
        const std::string sealed = m_secrecy->seal(chunk.seq, chunk.stream, chunk.data);

        if (sealed.empty())
        {
            return log("error", {},
                       "command " + commandId + ": a piece of its output could not be encrypted and was not sent");
        }

        json.set("stream", SealedOutput::kStream).set("data", sealed);
    }

    queueRecord(json);
}

void AgentEngine::onScriptDone(const std::string& commandId, const ScriptResult& result)
{
    m_scriptRunning = false;
    m_scriptId.clear();
    m_scriptPause = false;
    m_pauseUntil.erase(commandId);

    if (m_secrecy->seals(commandId))
    {
        // says that this is all of it, which the server could otherwise hide
        const base::Json last = base::Json()
                                    .set("outcome", result.outcome())
                                    .set("code", result.code())
                                    .set("exit_code", result.exitCode)
                                    .set("bytes", result.bytes);

        onScriptChunk(commandId, { m_secrecy->lastSeq() + 1, SealedOutput::kEnd, last.dump() });
        m_secrecy->end();
    }

    base::Json checks = base::Json::Array{};

    for (const ScriptResult::Check& c : result.checks)
    {
        checks.push(base::Json().set("name", c.name).set("pass", c.pass));
    }

    base::Json json;

    json.set("type", "command_result")
        .set("machine", machineHash())
        .set("command", commandId)
        .set("outcome", result.outcome())
        .set("code", result.code())
        .set("final", true)
        .set("exit_code", result.exitCode)
        .set("timed_out", result.timedOut)
        .set("bytes", result.bytes)
        .set("truncated", result.truncated)
        .set("checks", std::move(checks));

    if (!result.error.empty())
    {
        record("warn", {}, "command " + commandId + ": " + result.error);
    }

    record("info", {},
           "command " + commandId + " (run-script): " + result.outcome() +
               (result.code().empty() ? "" : " (" + result.code() + ")"));
    queueRecord(json);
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
    if (const std::string code = m_secrecy->open(&*taken.command, &why); !code.empty())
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
            maybeQueueTrust(); // only then: what is queued here goes out at once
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
        if (SystemReport::tells(c.what) && m_systemEvents.size() < SystemReport::kMostEvents)
        {
            m_systemEvents.push_back({ c.id, c.what, c.why });
        }
    }

    maybeQueueSystem();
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
    const bool inUse =
        (m_desk && m_desk->active()) || (m_terminal && m_terminal->active()) || (m_manage && m_manage->active());
    if (busy() || inUse || !workInTheWay().empty())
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

    if (m_tickets.size() > 64)
    {
        m_tickets.clear();
    }

    for (const auto& [session, ticket] : answer["tickets"].object())
    {
        m_tickets[session] = ticket.asString();
    }

    const auto done = [this](const Joining::Result& r)
    {
        record(r.ok ? "info" : "warn", {},
               r.ok ? "this machine has a new key" : "this machine could not renew its key: " + r.message);
    };

    m_joining->renewIfDue(base::Time::now(), done);
}

std::string AgentEngine::ticketFor(const std::string& session) const
{
    const auto it = m_tickets.find(session);

    return it == m_tickets.end() ? std::string() : it->second;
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

    if (os == base::Os::Linux && !PackageManager::detect(m_config.osPackages.manager))
    {
        out.lack(CommandAction::Packages, Why::NoManager);
    }

    if (m_desk)
    {
        m_desk->describe(&out);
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

// The package is downloaded and verified: keep it, remember the release (with its notes) and wait (for the user, a
// maintenance window, a scheduled time, or the rollout reaching this machine).
void AgentEngine::holdReady(Job& j, const std::string& reason, const std::optional<base::TimePoint>& until)
{
    const PendingRelease old = pending(j.spec.product);
    const auto merge = HoldRule::merge(old.version(), old.reason(), j.spec.version, reason);
    const bool ahead = HoldRule::fetchedAhead(reason);
    const bool approval = reason == "approval";
    const std::string state = approval ? "awaiting-approval" : "ready";
    const PendingRelease release = holdRecord(j, reason, until, old, merge);

    if (!merge.keepOld)
    {
        setPending(j.spec.product, release);
    }

    m_db.updateJob(j.id, state, approval ? "approval" : "ready", 0.6, {});

    if (!merge.keepOld)
    {
        ProductRecord rec = productRecord(j.spec.product);

        if (!ahead)
        {
            rec.state = state; // a package fetched ahead of time is not an update for this machine yet
        }

        m_db.upsertProduct(rec);
    }

    log("info", j.spec.product, holdMessage(j.spec.version, reason, until));

    base::Json ev = release.json();

    ev.set("product", j.spec.product);

    if (approval)
    {
        queueReport(j, "awaiting-approval", {});
        ev.set("notify", release.text("mode") == "ask");
        emitEvent("approvalNeeded", ev);
    }
    else if (!ahead)
    {
        emitEvent("updateReady", ev);
    }

    emitEvent("jobFinished", jobFinishedEvent(j, true, state, {}, j.clock.elapsedMs() / 1000.0));
    endInstallLog(j, "held"); // downloaded and verified; installing it later is a job (and a log) of its own
    jobGone();
    armDueTimer();

    if (reason == "in-use")
    {
        bringWindowBack();
        m_openTimer.start(openAppInterval());
    }

    maybeQueueState();
    emitEvent("stateChanged", status());
    pump();

    if (!busy())
    {
        notifyIdle();
    }
}

// The record kept for a held release (the "pending.<product>" setting): what it is, since when and why it waits.
PendingRelease AgentEngine::holdRecord(const Job& job, const std::string& reason,
                                       const std::optional<base::TimePoint>& until, const PendingRelease& old,
                                       const HoldRule::Merge& merge) const
{
    PendingRelease release;

    if (merge.keepSince && old.has("since"))
    {
        release.set("since", old.member("since"));
    }
    else
    {
        release.setTime("since", m_now());
    }

    release.set("version", job.spec.version)
        .set("from", job.from)
        .set("mode", installModeFor(job.spec.product))
        .set("reason", reason)
        .set("notes", base::Text::leftUtf16(job.manifest.notesMarkdown, 64 * 1024));

    if (job.manifest.released)
    {
        release.set("released", base::Time::toIso(*job.manifest.released, false));
    }

    if (reason == "attended")
    {
        release.set("external", base::Json()
                                    .set("installer", job.artifact.installer->toJson())
                                    .set("sha256", job.artifact.sha256)
                                    .set("size", double(job.artifact.size))
                                    .set("url", job.artifact.url));
    }

    if (until)
    {
        release.setTime("installAt", *until);
    }

    for (const char* key : { "approved", "when" })
    {
        if (merge.keepApproval && old.has(key))
        {
            release.set(key, old.member(key));
        }
    }

    if (reason == "in-use")
    {
        release.set("app", job.openApp);

        if (!job.spec.automatic)
        {
            release.set("approved", true).set("when", "now");
        }
    }

    if (job.spec.forceAfterHours >= 0 && !HoldRule::fetchedAhead(reason))
    {
        base::TimePoint base = release.time("since").value_or(m_now());

        if (const auto fl = Lookup::value(m_targetInfo, job.spec.product).floor; fl && *fl > base)
        {
            base = *fl;
        }

        release.setTime("forceAt", base + std::chrono::hours(job.spec.forceAfterHours));
    }

    return release;
}

std::string AgentEngine::holdMessage(const std::string& version, const std::string& reason,
                                     const std::optional<base::TimePoint>& until)
{
    if (reason == "attended")
    {
        return version + " is downloaded and verified; its installer needs you: start it from the agent window";
    }

    if (reason == "approval")
    {
        return version + " is downloaded and verified; waiting for approval to install it";
    }

    if (reason == "in-use")
    {
        return version + " is downloaded and verified; it installs once the application is closed";
    }

    if (HoldRule::fetchedAhead(reason))
    {
        return version + " is downloaded and verified ahead of time (" +
               (reason == "next" ? "announced" : "rollout not reached yet") +
               "); it installs when it becomes this machine's target";
    }

    const std::string when = until ? " until " + base::LocalTime::text(*until) : std::string();

    return version + " is downloaded and verified; installing waits for " +
           (reason == "window" ? "the maintenance window" : "its scheduled time") + when;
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

        ProductRecord rec = productRecord(product);

        if (rec.state == "awaiting-approval")
        {
            rec.state = "idle";
        }

        m_db.upsertProduct(rec);
    }

    record("info", product, ("version " + text + " skipped; a newer version will be offered again"));
    pruneCache(product);
    emitEvent("stateChanged", status());
    return true;
}

void AgentEngine::pruneCache(const std::string& product)
{
    const auto rec = m_db.product(product);
    std::vector<std::string> keep{ pending(product).version() };

    if (rec)
    {
        keep.insert(keep.end(), { rec->installedVersion, rec->previousVersion });
    }

    packageCache().prune(product, keep, m_config.keepPackages);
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
        .set("queued", int(m_queue.size()))
        .set("state", m_job ? "working" : (m_checking ? "checking" : "idle"))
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

    if (m_job)
    {
        base::Json job;

        job.set("id", m_job->id)
            .set("product", m_job->spec.product)
            .set("kind", m_job->spec.kind)
            .set("version", m_job->spec.version)
            .set("phase", m_job->phase);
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

} // namespace updraft::agent
