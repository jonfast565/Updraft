// +--------------------------------------------------------------------------------------------------+
// | File:        AgentEngine.h                                                                       |
// | Description: The update engine: polls the signed policy, resolves what each product should run,  |
// |              then executes install / update / rollback jobs one at a time through the phases     |
// |              resolve -> download -> verify -> preflight -> install -> health check -> commit (or |
// |              automatic rollback).                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AccountKeeper.h"
#include "updraft/agent/AdminTerms.h"
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/AgentIo.h"
#include "updraft/agent/ApprovedPackage.h"
#include "updraft/agent/BackgroundFact.h"
#include "updraft/agent/BootServer.h"
#include "updraft/agent/BundleRunner.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/Chosen.h"
#include "updraft/agent/CommandIntake.h"
#include "updraft/agent/ConsoleNeeds.h"
#include "updraft/agent/DeskBroker.h"
#include "updraft/agent/DiskCollector.h"
#include "updraft/agent/ExternalInstaller.h"
#include "updraft/agent/ExternalResult.h"
#include "updraft/agent/FetchQueue.h"
#include "updraft/agent/FileFetcher.h"
#include "updraft/agent/HoldRule.h"
#include "updraft/agent/HomeUpdates.h"
#include "updraft/agent/InstallLogStream.h"
#include "updraft/agent/Joining.h"
#include "updraft/agent/ManageBroker.h"
#include "updraft/agent/MessageKeeper.h"
#include "updraft/agent/NearbyFetch.h"
#include "updraft/agent/NearbyServer.h"
#include "updraft/agent/PackageCache.h"
#include "updraft/agent/PackageProducts.h"
#include "updraft/agent/PackageRunner.h"
#include "updraft/agent/PendingRelease.h"
#include "updraft/agent/PostureRunner.h"
#include "updraft/agent/ProductConfig.h"
#include "updraft/agent/Reboot.h"
#include "updraft/agent/Removal.h"
#include "updraft/agent/ReportOutbox.h"
#include "updraft/agent/RestartKeeper.h"
#include "updraft/agent/ScriptChunk.h"
#include "updraft/agent/ScriptResult.h"
#include "updraft/agent/ScriptSecrecy.h"
#include "updraft/agent/SelfService.h"
#include "updraft/agent/SelfUpdate.h"
#include "updraft/agent/SoftwareIcons.h"
#include "updraft/agent/SystemRunner.h"
#include "updraft/agent/TaskRunner.h"
#include "updraft/agent/TerminalBroker.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent/VmRunner.h"
#include "updraft/agent/WakeLine.h"
#include "updraft/agent/WakeSender.h"
#include "updraft/base/SystemStats.h"
#include "updraft/base/Version.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/github/ReleaseDocuments.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/ScopedHttpClient.h"
#include "updraft/io/ScopedScheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/model/AcceptedSerials.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/AssignedRecord.h"
#include "updraft/model/GoingBack.h"
#include "updraft/model/InstallGate.h"
#include "updraft/model/InstallPermit.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/PackageTarget.h"
#include "updraft/model/Policy.h"
#include "updraft/model/PolicyTarget.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/model/SoftwareOffer.h"
#include "updraft/model/SystemReport.h"
#include "updraft/state/ProductRecord.h"
#include "updraft/state/StateDb.h"
#include "updraft/swap/SwapPlan.h"
#include "updraft/transfer/DownloadManager.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/RunResult.h"

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <utility>

namespace updraft::agent
{

struct WorkerHost;

// The update engine: polls the signed policy, resolves what each product should run, then executes install /
// update / rollback jobs one at a time through the phases
//   resolve -> download -> verify -> preflight -> install -> health check -> commit  (or automatic rollback).
// Hostable by the daemon (updraftd) or in-process by the tray app. Single-threaded apart from the install
// phase, which runs the UDS interpreter on a worker thread with its own database connection.
class UPDRAFT_AGENT_EXPORT AgentEngine : private SelfUpdate::Host
{
public:
    AgentEngine(AgentConfig config, AgentIo io);
    ~AgentEngine() override;
    AgentEngine(const AgentEngine&) = delete;
    AgentEngine& operator=(const AgentEngine&) = delete;

    // Opens the state db, repairs jobs interrupted by a crash (journal replay), arms the poll timer.
    bool start(std::string* err);

    void ownFileChanged(); // somebody here changed the settings: read them again when idle

    bool waitsWithSettings() const { return m_reloadWanted; }

    SystemReport::States systemStates() const; // how the operating system's settings stand; empty while nothing is kept
    void checkNow();                           // fetch policy now, enqueue what it requires
    bool install(const std::string& product, const std::string& version,
                 std::string* err); // explicit target (install/update/downgrade)
    bool rollback(const std::string& product, const std::string& version,
                  std::string* err); // empty version = the previous one
    bool cancel(int jobId);
    // Ask-before-install (install_mode ask / download-only): a release that is downloaded and verified waits for
    // approve() ("now": install at once; "window": at the next maintenance window) or skip() (never this version).
    bool approve(const std::string& product, const std::string& version, const std::string& when, std::string* err);
    // Attended vendor installers: start the held, verified installer in the user's session (per-user agent only).
    // A signed command accepted this licence for `product` (until the agent restarts); it adds to those of the grant.
    void acceptLicense(const std::string& product, const std::string& licence);
    // run-script commands: why one may not start now ("" = it may: scripts-off | interpreter | busy), then start it on
    // its own thread. Its output is reported as it arrives and its result when it ends.
    std::string scriptRefusal(const fleet::Script& script) const;
    bool startScript(const fleet::Command& command);
    // A signed fetch: downloads-off, host, size or busy (the queue is full; "" = it may start). startFetch runs it in
    // the background, or queues it behind the fetch already running.
    std::string fetchRefusal(const fleet::Fetch& fetch) const;
    bool startFetch(const fleet::Command& command);

    bool fetchWaits(const std::string& commandId) const { return m_fetchQueue.holds(commandId); }

    // A signed netboot: netboot-off, the boot server's problem (needs-system, boot-helper, interface, dnsmasq...) or
    // file.
    std::string netbootRefusal(const fleet::Netboot& netboot) const;
    bool startNetboot(const fleet::Command& command);

    const NearbyServer* nearbyServer() const { return m_nearbyServer.get(); }

    const BootServer* bootServer() const { return m_bootServer.get(); }

    // The software portal (Software.cpp): what the catalogue offers this machine, and what a person at it may do with
    // each package. Every
    // "why not" is a short code; "" = it may be done now.
    struct Offer
    {
        std::string id;
        std::string state;   // available | installed | update | working | waiting | unavailable | withdrawn
        bool system = false; // a package of the operating system's package manager
                             // what is here, and what would be
        std::string installed;
        std::string version;
        std::string install;
        std::string remove;
        std::string request;
        std::string assign; // why the fleet can't put it here
    };

    base::Json portal(std::size_t offset) const;           // the packages from there on, as many as fit one answer
    base::Json portalPackage(const std::string& id) const; // everything about one; empty when it is not shown here
    // The picture of a package, by the SHA-256 its summary names: {icon, png (base64)}, {icon, coming} until the event
    // softwareIcon {icon, ok}, or
    // {icon} when it can't be had. Empty: the catalogue names no such picture.
    base::Json portalIcon(const std::string& icon);
    std::string portalInstall(const std::string& id);
    std::string portalRemove(const std::string& id);
    std::string portalRequest(const std::string& id, const std::string& note);
    // An install of something the catalogue lets in is a choice of it. "" = it does; no-product, not-granted or
    // system-package.
    std::string offerRefusal(const std::string& product) const;
    bool installLater(const fleet::Command& command); // after the next look at the catalogue, which may be newer
    std::vector<std::string> productNames() const;
    // Takes a product off this machine: "" when it is under way, else why not. `command`: the signed one that asked,
    // whose result then follows for a system package (*later).
    std::string uninstall(const std::string& product, const std::string& command, bool* later);

    const Catalogue& catalogue() const { return *m_catalogue; }

    const Chosen& chosen() const { return *m_chosen; }

    void setPackageTools(std::vector<std::string> dirs) { m_packageDirs = std::move(dirs); } // before start(); tests

    std::string packagesRefusal(const fleet::Packages& packages) const;
    bool startPackages(const fleet::Command& command);

    bool packagesWait(const std::string& commandId) const { return m_packages && m_packages->waits(commandId); }

    const PackageRunner* packageRunner() const { return m_packages.get(); }

    std::string vmsRefusal(const fleet::Vms& vms) const;
    bool startVms(const fleet::Command& command);

    const VmRunner* vmRunner() const { return m_vms.get(); }

    std::string machineId() const { return machineHash(); } // as the fleet server knows this machine

    std::string startDesk(const fleet::Command& command, const std::string& envelope);
    std::string startTerminal(const fleet::Command& command);
    std::string startManage(const fleet::Command& command);
    std::string startRestart(const fleet::Command& command);
    std::string startCollect(const fleet::Command& command);
    std::string sendWake(const fleet::Command& command);
    // A signed script with times of its own: scripts-off, interpreter or too-many ("" = it is planned).
    std::string scheduleScript(const fleet::Command& command);

    TaskRunner* tasks() { return m_tasks.get(); }

    base::Json schedules() const; // [{id, name, next?}]: what runs by itself here, without `next` while it is paused
    std::string takeMessage(const fleet::Command& command);
    std::string changeAccount(const fleet::Command& command);

    MessageKeeper* messages() { return m_messages.get(); } // null while the owner's messages setting is off

    SelfService* selfService() { return m_self.get(); } // from start() on

    RestartKeeper* restarts() { return m_restarts.get(); } // null while the owner's restart setting is off

    base::TimePoint now() const { return m_now(); }

    // How this machine is restarted, and as whom the agent runs: tests replace it before start(), so none ever restarts
    // one.
    struct Restarter
    {
        std::function<std::string()> restart = &Reboot::run;
        std::function<BootMark()> boot = &BootMark::now;
        bool root = PackageRunner::isRoot();
    };

    void setRestarter(Restarter r) { m_restarter = std::move(r); }

    void note(const std::string& level, const std::string& message)
    {
        log(level, {}, message);
    } // the host's own line in the history

    DeskBroker* deskBroker() { return m_desk.get(); } // null while the owner's desktop setting is off

    // While set, an install or rollback queued streams its log under this fleet command's id (report.install_logs).
    // Who signed the fleet command being started, while it is being started: what a prompt or notice names.
    std::string machineHash() const; // what reports call this machine

    const Trust& trust() const { return m_trust->trust(); }

    const fleet::ApprovedBy& commandApprovedBy() const { return m_commandApprovedBy; }

    void setCommandApprovedBy(const fleet::ApprovedBy& by) { m_commandApprovedBy = by; }

    void setCommandLogId(const std::string& id) { m_commandLogId = id; }

    bool launchInstaller(const std::string& product, const std::string& version, std::string* err);
    bool skip(const std::string& product, const std::string& version, std::string* err);
    std::string installModeFor(const std::string& product) const;
    // Looks at the stored policy again without a network check: used when a scheduled time or window arrives, and after
    // the user approves a release (also public so tests can drive time with setClock()).
    void reevaluate();
    void setPaused(bool paused); // pauses automatic work; manual jobs still run

    // Stop, pause or resume one piece of work: what a signed command started (by its id: a script, a fetch running or
    // waiting, an install running or waiting, a packages command waiting) or, for the tray app, the install job
    // `jobId`. Only what can be undone is stopped (an install rolls back; a vendor installer, a package manager or a
    // hypervisor tool already running is not cut off). A pause lasts until resume or stop, or until `until` (at most
    // kMaxPauseHours away), when the work goes on by itself; it does not outlive the agent.
    struct WorkAnswer
    {
        std::string refusal; // "" | no-job | not-stoppable | not-pausable | not-paused | already-paused | cannot-pause
        bool pending =
            false; // it takes effect at the work's next safe point (a script's next poll, an install's next step)
    };

    static constexpr int kMaxPauseHours = 24;
    WorkAnswer controlWork(fleet::JobControl::Op op, const std::string& commandId,
                           std::optional<base::TimePoint> until = {});
    WorkAnswer controlJob(fleet::JobControl::Op op, int jobId);
    base::Json
    work() const; // the work under way, waiting or paused, by command id: kind, state and `can` (the tray app)

    bool paused() const { return m_paused; }

    // Injection points (tests; also lets a host feed in its own notion of "metered").
    void setClock(std::function<base::TimePoint()> now) { m_now = std::move(now); }

    // How often to look whether an application that keeps its update waiting was closed.
    void setSettingsInterval(std::chrono::milliseconds ms) { m_settingsEvery = ms; }

    void setOpenAppInterval(std::chrono::milliseconds ms) { m_openAppInterval = ms; }

    void setWindowOpener(std::function<std::string()> open) { m_openWindow = std::move(open); }

    // How often a paused piece of work checks whether its pause has run out (with setClock, tests need not wait 30 s).
    void setPauseCheckEvery(std::chrono::milliseconds every) { m_pauseCheckEvery = every; }

    // Self-update: invoked (after the install and its health check) when this process must be restarted to run the
    // code it just installed. updraftd quits with exit code 75 so its service manager restarts it.
    void setRestartHook(std::function<void(const std::string& product)> hook) { m_restartHook = std::move(hook); }

    void setMeteredProbe(std::function<bool()> metered) { m_metered = std::move(metered); }

    void setWakeDestinations(WakeSender::Destinations to) { m_wakeTo = std::move(to); } // before start(); tests

    void setAccountSystem(AccountKeeper::Make make)
    {
        m_accountSystem = std::move(make);
        m_mayChangeAccounts = true;
    } // before start()

    void setDiskCollector(BackgroundFact<DiskReport>::Collect collect)
    {
        m_diskCollect = std::move(collect);
    } // before start()

    void setSystemKeeper(SystemRunner::Make make)
    {
        m_systemMake = std::move(make);
    } // before start(); tests: another machine than this

    void setPostureCollector(PostureRunner::Collect collect)
    {
        m_postureCollect = std::move(collect);
    } // before start()

    // Why automatic work is currently held back ("" = not held): "paused", "outside the maintenance window", "metered
    // connection".
    std::string deferralReason() const;

    bool busy() const { return m_job != nullptr || !m_queue.empty() || m_checking; }

    base::Json status() const;
    base::Json products() const;         // an array
    base::Json history(int limit) const; // an array, newest first
    base::Json jobs(int limit) const;    // recent installs/updates/rollbacks with timing, newest first

    const AgentConfig& config() const { return m_config; }

    StateDb& db() { return m_db; }

    // Listeners, called on the engine's thread in the order they were added. An id removes one again.
    using EventListener =
        std::function<void(const std::string& name, const base::Json& params)>; // jobProgress, jobFinished, log, ...
    int addEventListener(EventListener l);
    int addIdleListener(std::function<void()> l); // queue drained and no check in flight
    void removeListener(int id);

private:
    static constexpr const char* kOwnDebs = "own.debs"; // version -> SHA-256 of the agent's packages in the cache
    struct Job;

    struct Spec
    {
        std::string product;
        std::string version;
        std::string kind; // install | update | rollback | uninstall
        bool automatic = false;
        bool approved = false;    // ask mode: the user approved it (or the policy's grace period ran out)
        int forceAfterHours = -1; // from the policy's channel: how long it may wait for approval
        std::string
            // "rollout" | "next": fetched ahead of time, it is not (yet) this machine's target: download, verify, hold
            prestage;
        std::string logId;  // report.install_logs: the fleet command that asked for it ("" = a log id of its own)
        bool held = false;  // paused by a signed command while it waits: pump() passes over it
        std::string undoes; // goes back from this version, whose health check failed
    };
    // Work control (WorkControl.cpp): what a command id names here, and a handler for each op on each kind.
    enum class WorkKind
    {
        None,
        Script,
        Fetch,
        FetchQueued,
        Install,
        InstallQueued,
        Packages,
        PackagesQueued,
        Vm,
        Restart,
        Collect,
        Task
    };

    struct WorkRef
    {
        std::string command;
        int job = 0; // the tray app's install job id, when there is no command
    };

    using WorkHandler = WorkAnswer (AgentEngine::*)(const WorkRef&);

    struct WorkHandlers
    {
        WorkHandler stop;
        WorkHandler pause;
        WorkHandler resume;
    };

    using Gate = InstallGate::Result;

    static const std::map<WorkKind, WorkHandlers>& workHandlers();
    static const char* workKindName(WorkKind k);
    WorkKind workOf(const WorkRef& w) const;
    WorkAnswer controlRef(fleet::JobControl::Op op, const WorkRef& w, std::optional<base::TimePoint> until);
    WorkAnswer taskStop(const WorkRef& w);
    WorkAnswer taskPause(const WorkRef& w);
    WorkAnswer taskGo(const WorkRef& w);

    WorkAnswer noJob(const WorkRef&) { return { "no-job" }; }

    WorkAnswer notStoppable(const WorkRef&) { return { "not-stoppable" }; }

    WorkAnswer notPausable(const WorkRef&) { return { "not-pausable" }; }

    WorkAnswer notPaused(const WorkRef&) { return { "not-paused" }; }

    WorkAnswer scriptStop(const WorkRef& w);
    WorkAnswer scriptPause(const WorkRef& w);
    WorkAnswer scriptGo(const WorkRef& w);
    WorkAnswer fetchStop(const WorkRef& w);
    WorkAnswer fetchPause(const WorkRef& w);
    WorkAnswer fetchGo(const WorkRef& w);
    WorkAnswer queuedFetchStop(const WorkRef& w);
    WorkAnswer queuedFetchPause(const WorkRef& w);
    WorkAnswer queuedFetchGo(const WorkRef& w);
    WorkAnswer installStop(const WorkRef& w);
    WorkAnswer installPause(const WorkRef& w);
    WorkAnswer installGo(const WorkRef& w);
    WorkAnswer queuedInstallStop(const WorkRef& w);
    WorkAnswer queuedInstallPause(const WorkRef& w);
    WorkAnswer queuedInstallGo(const WorkRef& w);
    WorkAnswer queuedPackagesStop(const WorkRef& w);
    WorkAnswer queuedPackagesPause(const WorkRef& w);
    WorkAnswer queuedPackagesGo(const WorkRef& w);
    WorkAnswer restartStop(const WorkRef& w);
    WorkAnswer collectStop(const WorkRef& w);
    Spec* queuedSpec(const std::string& commandId);
    std::string installSafety(const Job& j) const; // "" when the running install can be stopped and rolled back
    base::Json installWork(const Job& j) const;
    static base::Json canDo(bool stop, bool pause, bool resume);
    void onScriptPaused(const std::string& commandId, bool paused);
    void onInstallHolding(Job& j, bool holding);
    void reportPaused(const std::string& commandId, bool paused, const std::string& goingCode);
    void expirePauses();

    static std::string leaseKey(const WorkRef& w) { return w.job ? "job:" + std::to_string(w.job) : w.command; }

    // agent.json's, else one chosen from the catalogue: allProducts() has copies, because a choice can go while they
    // are looked through.
    const ProductConfig* productConfig(const std::string& name) const;
    std::vector<ProductConfig> allProducts() const;
    bool managed(const std::string& name) const; // named in agent.json, or the agent itself
    void refreshOwn();                           // whether the agent keeps itself up to date (OwnUpdate)
    void refreshParts();                         // the same for the other programs of Updraft here (OwnParts)
    void notePart(const std::string& id, const std::string& dir, const std::string& version);
    std::optional<ExternalResult>
    openPart(const std::string& product) const; // one that has to be closed before it is replaced, and isn't
    std::string staysUp(const std::string& folder,
                        const std::atomic<bool>& stop) const; // "" or why not; on a worker thread
    std::chrono::milliseconds openAppInterval() const;
    std::string platformFor(const std::string& product) const; // which of a release's artifacts is this machine's
    std::optional<ExternalResult> openOwnProgram() const;
    std::string windowProgram() const;
    bool windowWaits() const; // it has to close for its update
    void bringWindowBack();   // after it closed itself for its own update
    void noteOwnVersion();

    // looked up once for all packages
    struct Here
    {
        std::optional<Policy> policy; // none: nothing new may be installed now
        std::string manager;          // the system's package manager, "" = none is used
    };

    Here here() const;
    Offer offerOf(const std::string& id, const Here& h) const;
    std::string targetOf(const Catalog::Package& p, const Grant& g, const Here& h, std::string* version) const;
    SoftwareOffer::Facts removalFacts(const std::string& id) const; // as much of them as removing it asks for

    std::string removeRefusal(const std::string& id, bool person) const
    {
        return SoftwareOffer(removalFacts(id)).remove(person);
    }

    std::string systemRefusal(const Grant& g) const;
    bool isInOwnPackage(const std::string& product) const; // Updraft Fleet, before it is there
    void phaseFeature(Job& j);
    const std::string& consoleLacks() const; // why Updraft Fleet can't be on this computer
    bool askedLately(const std::string& id) const;
    std::vector<std::string> shownPackages(const Here& machine) const;
    void addShown(const Catalog& catalog, const Here& machine, std::vector<std::string>* ids) const;
    base::Json summaryOf(const std::string& id, const Here& h) const;
    std::string installedOf(const std::string& id) const;
    std::string systemManager() const;
    std::string choose(const std::string& product, Chosen::By by);
    bool installFor(Chosen::By by, const std::string& product, const std::string& version, std::string* err);
    // What the fleet puts on this machine (AssignedSoftware): installs what is missing, a few times at most.
    void followAssigned();
    void keepAssigned(const std::string& id); // it is here: from now on it is the fleet's choice
    void putAssigned(const std::string& id, const Offer& offer);
    std::string assignedWhy(const std::string& id, const AssignedSoftware::Item& item,
                            const Here& h) const; // why it isn't here, "" = it is on its way
    AssignedRecord assignedRecord() const;
    std::string installSystem(const Chosen::Entry& e, const PackageTarget& target);
    void removeSystem(const std::string& product, const std::string& command);
    void rememberVersion(const std::string& product, const std::string& version);
    void rememberVersions(const PackageJob::Result& result);
    void rememberPackage(const std::string& package, const std::string& version,
                         const std::map<std::string, std::string>& names);
    bool systemInstalled(const std::string& product, const std::string& version);
    void systemChanged(const fleet::Packages& p, const PackageJob::Result& r);
    void dropUnfinishedChoices();
    void forgetFailedChoice(const std::string& product);
    void refreshChoices();
    std::vector<ProductConfig> systemProducts() const;
    void softwareChanged();
    void softwareFailed(const std::string& product, const std::string& kind);
    void maybeQueueSoftware();
    void fetchCatalogue(std::function<void()> then);
    void settleLateInstalls();
    std::string grantRefusal(const std::string& product, const Artifact& art, bool rollback = false) const;
    InstallPermit::Facts permitFacts(const std::string& product, const Artifact& art, bool rollback) const;
    void phaseRemove(Job& j);
    void finishRemoval(const Removal::Result& r);
    bool removing(const std::string& product) const;
    std::string cachePath(const std::string& product, const std::string& version) const;
    PackageCache packageCache() const;

    std::string dbPath() const { return m_config.stateDir + "/updraft.db"; }

    // steps of the constructor, in this order
    void makeCatalogue();
    void makeMembership();
    void makeSource();
    void connectTimers();
    void connectDownloads();
    void onDownloadProgress(const DownloadProgress& download);
    void onDownloadFinished(int id);
    void onDownloadFailed(int id, const base::Error& error);

    // steps of start(), in this order
    bool openState(std::string* err);
    void addProductRecords();
    void checkIdentity();
    bool restoreAccepted(std::string* err);
    void rememberBadVersions();
    void startParts();
    static bool refused(std::string* err, const std::string& why); // always false, for the caller to return

    void scheduleNext();
    void dropOriginalsWork();
    void recoverInterrupted();
    void applyPolicy(const Policy& policy);
    void finishCheck();
    void failCheck(const std::string& level, const std::string& message);
    void useStoredPolicy();
    void onPolicyFetched(base::Result<FetchedFile> doc);
    void acceptPolicy(const std::string& bytes, const std::string& sig, const std::string& etag);
    void storeAndApply(const Policy& policy, const std::string& bytes, const std::string& etag,
                       const std::string& signer);
    ResolveContext resolveContext(const ProductConfig& pc) const;
    // What the policy has for it, unless that takes this machine back without a person's word (StepBack.h).
    Resolution resolved(const Policy& policy, const ResolveContext& ctx) const;

    GoingBack goingBack(const Policy& policy) const
    {
        return { m_trust->trust(), policy, m_policySerials.newestBy(), machineHash(), m_now() };
    }

    bool hasJobFor(const std::string& product) const;
    // While a job waited, another may have installed something newer, or the policy changed: what nobody chose is asked
    // again before it starts.
    bool stillWanted(const Spec& spec) const;
    void dropUnwanted();
    static std::string jobKind(const Resolution& res); // install, update, rollback or "" for the policy's answer
    bool scheduleTarget(const ProductConfig& pc, const Resolution& res, const PolicyTarget& ti,
                        const std::string& deferral, bool blocked, std::set<std::string>& wanted);
    bool releaseHeld(const std::string& product, const std::string& v, const PolicyTarget& ti, Spec& spec);
    void scheduleFetchAhead(const ProductConfig& pc, const std::optional<PolicyTarget::Ahead>& pre, bool blocked,
                            bool enqueued, std::set<std::string>& wanted);
    void releaseUnwanted(const std::string& product, const std::set<std::string>& wanted);
    bool enqueue(const Spec& spec, std::string* err);
    std::string refusedByPolicy(const std::string& product, const base::Version& v) const;
    // Empty when going from `from` back to `to` is undoing a recent update (see AgentConfig::undoWindowHours), else why
    // not.
    std::string undoRefusal(const std::string& product, const base::Version& from, const base::Version& to) const;
    void pump();
    int waitingJobs() const;
    void jobGone();

    // job phases
    void phaseResolve(Job& j);
    void phaseDownload(Job& j);
    void phasePreflight(Job& job);
    void downloadFromSource(Job& j);
    void downloadFull(Job& j);
    void finishDelta(Job& j);
    void onRelease(Job& j, base::Result<Release> rel);
    void acceptManifest(Job& job, const std::string& bytes, const std::string& sig);
    std::string versionRefusal(const Job& j, const Manifest& m);
    std::string manifestRefusal(const Job& job, const Manifest& manifest);
    Gate preflightGate(const Job& job) const; // why an automatic job may not go on to its installation
    void phaseInstall(Job& j);
    PendingRelease holdRecord(const Job& job, const std::string& reason, const std::optional<base::TimePoint>& until,
                              const PendingRelease& old, const HoldRule::Merge& merge) const;
    static std::string holdMessage(const std::string& version, const std::string& reason,
                                   const std::optional<base::TimePoint>& until);
    bool approveNow(const std::string& product, const std::string& v, PendingRelease p, std::string* err);
    bool approveForWindow(const std::string& product, const std::string& v, PendingRelease p, std::string* err);
    bool approveAt(const std::string& product, const std::string& v, PendingRelease p, base::TimePoint at,
                   std::string* err);

    // A copy of what the install worker thread needs: it shares nothing with the engine but the cancel flag.
    struct InstallWork
    {
        int id;
        std::string pkg;
        std::string sha;
        std::string from;
        std::string instDir;
        std::string dbFile;
        std::string stateDir;
        std::string mode;
        AgentConfig cfg;
        std::atomic<bool>* cancel;
        std::atomic<bool>* pause;
    };

    static std::string installMode(const std::string& from,
                                   const base::Version& target); // install, upgrade, downgrade or repair

    // The same for the thread that runs a vendor's installer.
    struct ExternalWork
    {
        int id;
        std::string product;
        InstallerSpec spec;
        std::string file;
        std::string sha;
        std::int64_t size;
        std::string os;
        std::atomic<bool>* cancel;
        base::Json old; // what to remove before going back
        ExternalInstaller::Applications apps;
    };

    uds::RunResult runInstall(const InstallWork& work);
    // On the worker thread: each hands what it is told to the engine's thread.
    void connectHost(WorkerHost& host, int id);
    void postPreparing(int id, double fraction, const std::string& stage);
    void postOperation(int id, int index, int count, const std::string& text);
    void postStep(int id, std::int64_t done, std::int64_t total, const std::string& item);
    ExternalResult runExternal(const ExternalWork& work);
    void onExternalDone(int id, const std::string& product, const ExternalResult& external);
    void postToJob(int id, std::function<void(Job&)> f);
    void phaseExternal(Job& job);
    ExternalInstaller::Applications applicationsFor(const std::string& product) const;
    void onApplicationOpen(int jobId, const ExternalResult& r);
    base::Json vendorRecord(const std::string& product) const;
    static base::Json vendorRecordFor(const Job& j);
    base::Json productJson(const ProductConfig& pc) const;
    std::string changeableDir(const ProductConfig& pc) const; // where its setup can change it; "" = it can't
    void emitEvent(const std::string& name, const base::Json& params);
    void notifyIdle();
    ProductRecord productRecord(const std::string& name) const;
    static base::Json jobFinishedEvent(const Job& j, bool ok, const std::string& state, const std::string& error,
                                       double seconds);
    std::string vendorRollbackRefusal(const std::string& product) const;
    static ExternalResult removeVendorInstall(const base::Json& old, const std::string& os,
                                              const ExternalInstaller::Host& host);
    void forgetVendorInstall(const std::string& product);
    std::map<std::string, std::set<std::string>> m_acceptedLicenses; // product -> licences signed commands accepted
    void phaseHealthCheck(Job& j);
    void onInstallDone(int jobId, const uds::RunResult& r);
    void probeHealth(int id, const std::vector<std::string>& cmd, int timeoutMs,
                     const std::atomic<bool>& stop); // on a worker thread
    void onHealthDone(Job& j, bool ok, const std::string& why);
    void finishJob(bool ok, const std::string& state, const std::string& error);
    void settleSucceeded(const Job& job);
    void settleFailed(const Job& job);
    void tellFinished(Job& job, bool ok, const std::string& state, const std::string& error);
    void failJob(const std::string& phase, const std::string& error);
    static std::pair<double, double> shareOf(const std::string& phase);
    void progress(Job& j, const std::string& phase, double phaseFraction, const std::string& detail,
                  base::Json extra = {});

protected: // for tests
    // record: what was done to this machine, by whom, and what came of it; always kept. log: the rest, from the owner's
    // log.level up.
    void record(const std::string& level, const std::string& product, const std::string& message);
    void said(const std::string& level, const std::string& product, const std::string& message);
    void log(const std::string& level, const std::string& product, const std::string& message);

private:
    static std::string downloadName(const std::string& url);

    void pruneCache(const std::string& product);
    PendingRelease pending(const std::string& product) const; // the release waiting for approval (empty = none)
    void setPending(const std::string& product, const PendingRelease& p);
    // The package is downloaded and verified but must not be installed yet. reason: approval | window | scheduled |
    // rollout | next.
    void holdReady(Job& j, const std::string& reason, const std::optional<base::TimePoint>& until);

    // What the policy says about a product's target (kept from the last time the policy was applied)
    base::TimePoint publisherNext(const std::string& product,
                                  base::TimePoint now) const; // the publisher's floor for the product, or now
    // Why a release may not be installed yet ("" = go ahead), and until when if that is known. In this order:
    //   1. the publisher's schedule (install_at / host-group schedule) is a floor: nothing installs before it;
    //   2. in ask / download-only mode, approval (or the policy's force_after_hours running out);
    //   3. a time the user chose;
    //   4. otherwise the admin's install_schedule, else the maintenance window.
    Gate installGate(const std::string& product, const PendingRelease& pending) const;
    bool downloadsBlocked() const; // paused, or on a metered connection
    void updatePendingGate(const std::string& product, PendingRelease p, const Gate& g);
    void armDueTimer();
    void watchOpenApps();
    void queueReport(const Job& j, const std::string& outcome, const std::string& error);
    void flushReports();
    void joinFleet();
    bool serverRefused(const base::Json& answer);
    void serverAnswered(const base::Json& answer);
    void startSelfService();
    std::vector<HelpRequest::Problem> problemsForHelp() const;
    void settingsRound();  // tries the server again while settings are on trial, and goes back when it stays away
    void reloadWhenIdle(); // "reloadPending": the host starts the agent anew with its new settings
    std::string ticketFor(const std::string& session) const;
    void queueRecord(const base::Json& r); // into the outbox, then a flush on the next turn of the loop
    std::unique_ptr<ReportOutbox> makeOutbox();
    // What this machine has and what it is about to do, for the fleet view (sent when it changes, and at least daily)
    void maybeQueueState();
    bool awaitsFirstPolicy(const base::Error& e) const;
    void maybeQueueWake();
    void
    // report.telemetry, report.posture: scalar facts for the console, at most once per check interval
    maybeQueueTelemetry();
    void maybeQueueDisks();
    void maybeQueueSystem();
    void maybeQueueAccounts();
    void queueAdminTerms(); // those there are or were lately; nothing on a machine that never had any
    void
    // report.disks: every volume and the health of the disks, at most hourly; once more, empty, after it was turned off
    startAccountKeeper();
    bool postureReady(base::TimePoint now); // false while it is being collected; the report waits for it
    // Looks for a newer trust file at the update source, then goes on, whatever came of it.
    void fetchTrust(std::function<void()> then);
    // Asks for the files without the token, and goes on without it when everybody may have them.
    void lookWithoutToken(std::function<void(bool open)> then);
    void takeTrust(const FetchedFile& file, const std::string& sig, std::function<void()> then);
    std::optional<Policy> storedPolicy() const;
    void fetchPolicy();
    void maybeQueueTrust();
    base::Json stateOf(const ProductConfig& pc) const;
    // report.commands: envelopes from the server's reply; each is verified (accounts and rights, expiry, serial,
    // target) before it runs
    void handleCommands(const base::Json& envelopes);
    void handleCommand(const std::string& envelope);
    void flushSoon();                         // on the next turn of the loop
    fleet::Abilities abilities() const;       // what no command can do here
    base::Json::Object commandFields() const; // what this machine tells the server so it knows which commands to send
    void startWakeLine();
    void hinted(std::optional<std::chrono::steady_clock::time_point>
                    check);       // the server said that there is something for this machine
    bool fleetHasUpdates() const; // the update source is the fleet's own server
    void queueCommandResult(const std::string& commandId, const std::string& outcome, const std::string& code,
                            const fleet::ApprovedBy& by = {});
    void onScriptChunk(const std::string& commandId, const ScriptChunk& chunk);
    void jobLine(Job& j, const std::string& line,
                 bool error = false); // the UI's jobLog event, and the streamed install log
    void beginInstallLog(Job& j);
    void endInstallLog(Job& j, const std::string& state);
    bool streamsInstallLog(const std::string& commandId) const;
    void onScriptDone(const std::string& commandId, const ScriptResult& result);
    void runFetch(const std::string& commandId, const fleet::Fetch& fetch, std::int64_t lastSeq);
    void onFetchDone(const std::string& commandId, const FileFetcher::Result& result);
    void reportFetch(const std::string& commandId, const FileFetcher::Result& result); // its final result
    void resumeFetch(); // a fetch the agent was in the middle of when it stopped, and the ones waiting behind it
    void queueFetch(const fleet::Command& command);
    void startNextFetch();
    void saveFetchQueue();
    BootServer::Host bootServerHost();
    void startBootServer();
    void startNearby();
    void shareWithFleet(); // the machines nearby whose certificates count
    void stopDownload(Job& j);
    void startPackageRunner();
    void abandonPackages(const std::string& saved);
    PackageRunner::Options packageOptions(const std::string& holds);
    PackageRunner::Host packageHost();
    PackageProducts::Host packageProductsHost();
    void startVmRunner();
    void startDeskBroker();
    void startTerminalBroker();
    void startManageBroker();
    bool wantsTwoPeople() const; // for anything
    void startRestartKeeper();
    void startTaskRunner();
    void startMessageKeeper();
    void startBundleRunner();
    std::string workInTheWay() const; // what a restart waits for
    void reportSession(const std::string& id, const std::string& outcome, const std::string& code);
    std::map<std::string, std::string> bootDiskLoaders() const;
    void reportPackages(const std::string& commandId, const PackageJob::Result& result);
    void installGuestTools();
    void finishSavedNetboot(const base::Json& saved, const std::string& outcome, const std::string& code);
    base::TimePoint m_startedAt = base::Time::now();
    base::SystemStats::CpuTimes
        m_cpuAtLastReport; // processor load is measured between two reports, so the first report has none
    void requestRestart(const std::string& product);
    // Self-update hand-off to updraft-swap (see updraft/swap/Swap.h)
    void phaseWayBack(Job& j, const std::string& mode);
    void downloadWayBack(Job& j, const ApprovedPackage::Found& found);
    void noWayBack(const std::string& why);
    bool ownDebIsHere(const Job& j) const;
    void noteOwnDeb(const std::string& version, const std::string& sha256, const std::string& other);
    void handOffSelfUpdate(Job& j, const std::string& mode);
    void selfUpdateLog(const std::string& level, const std::string& product, const std::string& message) override;
    void selfUpdateEvent(const std::string& name, const base::Json& params) override;
    void selfUpdateBadVersion(const std::string& product, const std::string& version) override;
    void selfUpdateSettled() override;
    selfswap::SwapPlan swapPlan(const Job& j, const std::string& mode) const;

    AgentConfig m_config;
    io::HttpClient& m_sharedHttp; // the host's; the outbox gets a scoped view of its own
    std::unique_ptr<io::ScopedScheduler>
        m_scheduler; // the host's scheduler: nothing posted runs after the engine is gone
    io::Reactor* m_reactor;
    std::unique_ptr<io::ScopedHttpClient>
        m_http; // the host's client: calls still in flight are aborted with the engine
    GitHubClient m_client;
    std::unique_ptr<ReleaseSource> m_source; // GitHub (through m_client) or a static host
    DownloadManager m_downloads;
    mutable StateDb m_db;
    std::unique_ptr<MachineIdentity>
        m_identity; // this machine's key, which signs what it sends; before the outbox and the wake line
    std::unique_ptr<Joining> m_joining;
    std::unique_ptr<CentralSettings> m_settings; // what the fleet decided for this machine
    io::Timer m_settingsTimer;                   // new settings are on trial, or wait for the agent to be idle
    std::chrono::milliseconds m_settingsEvery{ 5 * 60 * 1000 };
    int m_settingsRounds = 0;
    bool m_reloadWanted = false;
    bool m_ownFileChanged = false; // by somebody here: the reload is no start that counts for the fleet's settings
    std::map<std::string, std::string> m_tickets;            // session -> its pass for the relay
    std::chrono::steady_clock::time_point m_joinNotBefore{}; // after a code that did not work
    std::string m_serverRefusal;                             // why the server turned the last request down, said once
    std::unique_ptr<ReportOutbox> m_outbox;                  // fleet reports, on the same network manager
    io::Timer m_timer;
    std::optional<ProductConfig> m_own;           // the agent as a product, while it may update itself
    std::map<std::string, ProductConfig> m_parts; // the other programs of Updraft that are kept up to date here
    std::function<std::string()> m_openWindow;    // for whoever is at the screen; "" or why not
    std::string m_ownSaid;                        // why it may not, as last logged
    std::unique_ptr<SelfUpdate> m_selfUpdate;     // after the db and scheduler it uses
    io::Timer m_dueTimer;  // fires when a held release becomes installable (a schedule, a window)
    io::Timer m_openTimer; // runs while an update waits for its application to be closed
    std::chrono::milliseconds m_openAppInterval{ 60000 };
    std::map<std::string, PolicyTarget> m_targetInfo;
    std::deque<Spec> m_queue;
    std::unique_ptr<Job> m_job;
    int m_inARow = 0; // which job this is since the queue was last empty
    std::map<std::string, std::string>
        m_failedTarget; // product -> version that failed automatically (not retried until a manual action)
    std::map<std::string, std::int64_t>
        m_unvouched; // product -> the trust file that did not vouch for it: tried again with another one
    std::map<std::string, Resolution> m_lastResolution;
    bool m_paused = false;
    std::thread m_scriptThread; // the running run-script command, joined before the next and with the engine
    std::atomic<bool> m_scriptCancel{ false };
    std::atomic<bool> m_scriptPause{ false };            // while set, the script's process group is stopped
    bool m_scriptRunning = false;                        // engine thread only
    std::string m_scriptId;                              // the command it runs for
    std::unique_ptr<ScriptSecrecy> m_secrecy;            // scripts.encryption; made in start()
    std::string m_fetchId;                               // the command m_fetcher downloads for
    std::map<std::string, base::TimePoint> m_pauseUntil; // leaseKey -> when that pause ends by itself
    io::Timer m_pauseTimer;
    std::chrono::milliseconds m_pauseCheckEvery{ 30000 };
    std::unique_ptr<FileFetcher> m_fetcher;   // the running fetch command; engine thread only
    FetchQueue m_fetchQueue;                  // fetches waiting behind it, saved in the setting fetch.queue
    std::unique_ptr<WakeSender> m_wakeSender; // while the owner's wake.send is on
    WakeSender::Destinations m_wakeTo = &WakeSender::broadcasts;
    std::unique_ptr<NearbyFetch> m_nearby;              // while the owner names machines nearby
    std::unique_ptr<NearbyServer> m_nearbyServer;       // while the owner shares the cache
    std::unique_ptr<BootServer> m_bootServer;           // the boot server role, while the owner has it on
    std::unique_ptr<PackageRunner> m_packages;          // OS packages, while the owner's os_packages is on
    std::unique_ptr<PackageProducts> m_packageProducts; // after the runner it uses
    std::unique_ptr<VmRunner> m_vms;                    // virtual machines, while the owner's vms is on
    void startSystemKeeper();
    SystemKeeper systemKeeper(const SystemKeeper::Cancelled& cancelled) const;
    void systemLooked();
    bool settingsProven() const;
    void settingsReached();
    SystemRunner::Make m_systemMake;                 // empty: this machine
    std::vector<SystemReport::Event> m_systemEvents; // not reported yet
    std::unique_ptr<SystemRunner> m_system;          // while there is something to keep, or to put back
    std::optional<int> m_looked;             // how many exchanges with the server had begun when the last pass was over
    PostureRunner::Collect m_postureCollect; // empty: the machine's own
    std::unique_ptr<PostureRunner> m_posture; // while report.posture is on
    BackgroundFact<DiskReport>::Collect m_diskCollect = &DiskCollector::collect;
    std::unique_ptr<BackgroundFact<AccountReport>> m_accounts; // with report.accounts, made at the first report
    AccountKeeper::Make m_accountSystem = &AccountSystem::host;
    std::unique_ptr<AccountKeeper> m_accountKeeper;
    std::unique_ptr<AdminTerms> m_adminTerms; // also without accounts.enabled: what was given ends all the same
    std::optional<bool> m_mayChangeAccounts;
    std::unique_ptr<BackgroundFact<DiskReport>> m_disks; // while report.disks is on
    DiskReport m_disksBefore;                            // the last that was sent
    mutable std::optional<std::string> m_consoleLacks;   // consoleLacks(), as last found out
    std::unique_ptr<HomeUpdates> m_home;                 // of a machine without a fleet
    std::unique_ptr<TrustKeeper> m_trust;                // whose signatures count
    std::unique_ptr<Catalogue> m_catalogue;              // what the fleet offers, and which of it is let in
    std::unique_ptr<Chosen> m_chosen;                    // what of it was chosen for this machine
    std::unique_ptr<SoftwareIcons> m_icons;              // the pictures of it that somebody looked at
    std::map<std::string, std::string> m_softwareFailed; // product -> install | remove, when the last try did not work
    std::map<std::string, std::string> m_systemVersions; // product -> what the package manager said last
    std::vector<std::string> m_packageDirs;

    struct LateInstall
    {
        fleet::Command command;
        fleet::ApprovedBy by;
        bool nextCheck = false; // it came during a check, which may have looked too early
    };

    std::vector<LateInstall>
        m_late; // signed installs of something not known here yet; a restart loses them, and they are sent again
    AcceptedSerials m_policySerials{ Right::kPolicy };
    std::unique_ptr<CommandIntake> m_intake; // checks fleet commands before anything else sees them
    fleet::ApprovedBy m_commandApprovedBy;
    std::unique_ptr<TerminalBroker> m_terminal;
    std::unique_ptr<ManageBroker> m_manage;
    Restarter m_restarter;
    std::unique_ptr<RestartKeeper> m_restarts;
    std::unique_ptr<SelfService> m_self;
    std::unique_ptr<TaskRunner> m_tasks; // scripts with times of their own
    std::unique_ptr<MessageKeeper> m_messages;
    std::unique_ptr<BundleRunner> m_bundles; // while the owner's collect is on
    std::unique_ptr<WakeLine> m_wake;        // while report.live is on; after the outbox and the intake it uses
    std::unique_ptr<DeskBroker> m_desk;      // screen sharing and macros, while the owner's desktop is on
    std::string m_commandLogId;              // set while a fleet command calls install or rollback
    io::Timer m_logTimer;                    // sends a quiet install log's waiting lines
    std::string m_lastDeferral;
    std::function<base::TimePoint()> m_now = []
    {
        return base::Time::now();
    };
    std::function<bool()> m_metered;
    RelayConnector m_relay;
    manage::Machine::Make m_machine;
    std::mt19937 m_random
    {
        std::random_device{}()
    }; // poll jitter
    std::function<void(const std::string&)> m_restartHook;
    std::map<int, EventListener> m_eventListeners;
    std::map<int, std::function<void()>> m_idleListeners;
    int m_nextListener = 1;
    // m_checkAgain: something was published while one was under way
    bool m_checking = false;
    bool m_checkAgain = false;
    bool m_checkWhenSettled = false; // a check was due while the agent was still confirming its own update
    std::chrono::steady_clock::time_point m_checkBegan{};
    bool m_started = false;
    std::optional<base::TimePoint> m_lastCheck;
    std::string m_lastCheckError;
    bool m_nothingYet = false; // the last check found a fleet that has published nothing so far
};

} // namespace updraft::agent
