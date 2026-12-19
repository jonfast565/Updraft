#pragma once
#include "updraft/agent/AgentConfig.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/io/Http.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/agent/ExternalInstaller.h"
#include "updraft/agent/ReportOutbox.h"
#include "updraft/agent/PackageCache.h"
#include "updraft/agent/PolicyTarget.h"
#include "updraft/agent/HoldRule.h"
#include "updraft/model/Manifest.h"
#include "updraft/core/Version.h"
#include "updraft/model/Policy.h"
#include "updraft/state/StateDb.h"
#include "updraft/swap/Swap.h"
#include "updraft/transfer/DownloadManager.h"
#include "updraft/uds/Interpreter.h"

#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QJsonObject>
#include <QObject>
#include <QQueue>
#include "updraft/io/Timer.h"
#include <atomic>
#include <memory>

namespace updraft::io { class QtHttpClient; }

namespace updraft::agent {

struct QtProduct;
struct QtJob;
class QtState;

// The update engine: polls the signed policy, resolves what each product should run, then executes install /
// update / rollback jobs one at a time through the phases
//   resolve -> download -> verify -> preflight -> install -> health check -> commit  (or automatic rollback).
// Hostable by the daemon (updraftd) or in-process by the tray app. Single-threaded apart from the install
// phase, which runs the UDS interpreter on a worker thread with its own database connection.
class UPDRAFT_AGENT_EXPORT AgentEngine : public QObject {
    Q_OBJECT
public:
    explicit AgentEngine(AgentConfig config, QNetworkAccessManager *nam = nullptr, QObject *parent = nullptr);
    ~AgentEngine() override;

    // Opens the state db, repairs jobs interrupted by a crash (journal replay), arms the poll timer.
    bool start(QString *err);

    void checkNow();                                                       // fetch policy now, enqueue what it requires
    bool install(const QString &product, const QString &version, QString *err);   // explicit target (install/update/downgrade)
    bool rollback(const QString &product, const QString &version, QString *err);  // empty version = the previous one
    bool cancel(int jobId);
    // Ask-before-install (install_mode ask / download-only): a release that is downloaded and verified waits for
    // approve() ("now": install at once; "window": at the next maintenance window) or skip() (never this version).
    bool approve(const QString &product, const QString &version, const QString &when, QString *err);
    // Attended vendor installers: start the held, verified installer in the user's session (per-user agent only).
    // A signed command accepted this licence for `product` (until the agent restarts); it adds to external_installers.licenses.
    void acceptLicense(const QString &product, const QString &licence);
    bool launchInstaller(const QString &product, const QString &version, QString *err);
    bool skip(const QString &product, const QString &version, QString *err);
    QString installModeFor(const QString &product) const;
    // Looks at the stored policy again without a network check: used when a scheduled time or window arrives, and after
    // the user approves a release (also public so tests can drive time with setClock()).
    void reevaluate();
    void setPaused(bool paused);                                           // pauses automatic work; manual jobs still run
    bool paused() const { return m_paused; }
    // Injection points (tests; also lets a host feed in its own notion of "metered").
    void setClock(std::function<QDateTime()> now) { m_now = std::move(now); }
    // Self-update: invoked (after the install and its health check) when this process must be restarted to run the
    // code it just installed. updraftd quits with exit code 75 so its service manager restarts it.
    void setRestartHook(std::function<void(const QString &product)> hook) { m_restartHook = std::move(hook); }
    void setMeteredProbe(std::function<bool()> metered) { m_metered = std::move(metered); }
    // Why automatic work is currently held back ("" = not held): "paused", "outside the maintenance window", "metered connection".
    QString deferralReason() const;
    bool busy() const { return m_job != nullptr || !m_queue.isEmpty() || m_checking; }

    QJsonObject status() const;
    QJsonArray products() const;
    QJsonArray history(int limit) const;
    QJsonArray jobs(int limit) const;      // recent installs/updates/rollbacks with timing, newest first
    const AgentConfig &config() const { return m_config; }
    StateDb &db() { return m_db; }

signals:
    void event(const QString &name, const QJsonObject &params);   // jobProgress, jobFinished, policyUpdated, log, ...
    void idle();                                                    // queue drained and no check in flight

private:
    struct Job;
    struct Spec {
        QString product;
        QString version;
        QString kind;        // install | update | rollback
        bool automatic = false;
        bool approved = false;      // ask mode: the user approved it (or the policy's grace period ran out)
        int forceAfterHours = -1;   // from the policy's channel: how long it may wait for approval
        QString prestage;           // "rollout" | "next": fetched ahead of time, it is not (yet) this machine's target: download, verify, hold
    };

    const ProductConfig *productConfig(const QString &name) const;
    QString cachePath(const QString &product, const QString &version) const;
    PackageCache packageCache() const;
    QString dbPath() const { return QString::fromStdString(m_config.stateDir + "/updraft.db"); }

    void scheduleNext();
    void recoverInterrupted();
    void applyPolicy(const Policy &policy);
    void finishCheck();
    void failCheck(const QString &level, const QString &message);
    void useStoredPolicy();
    void onPolicyFetched(base::Result<FetchedFile> doc);
    void acceptPolicy(const QByteArray &bytes, const QByteArray &sig, const QByteArray &etag);
    void storeAndApply(const Policy &policy, const QByteArray &bytes, const QByteArray &etag);
    ResolveContext resolveContext(const ProductConfig &pc) const;
    bool hasJobFor(const QString &product) const;
    static QString jobKind(const Resolution &res);   // install, update, rollback or "" for the policy's answer
    bool scheduleTarget(const ProductConfig &pc, const Resolution &res, const PolicyTarget &ti, const QString &deferral, bool blocked, QSet<QString> &wanted);
    bool releaseHeld(const QString &product, const QString &v, const PolicyTarget &ti, Spec &spec);
    void scheduleFetchAhead(const ProductConfig &pc, const std::optional<PolicyTarget::Ahead> &pre, bool blocked, bool enqueued, QSet<QString> &wanted);
    void releaseUnwanted(const QString &product, const QSet<QString> &wanted);
    bool enqueue(const Spec &spec, QString *err);
    QString refusedByPolicy(const QString &product, const Version &v) const;
    // Empty when going from `from` back to `to` is undoing a recent update (see AgentConfig::undoWindowHours), else why not.
    QString undoRefusal(const QString &product, const QString &from, const Version &to) const;
    void pump();

    // job phases
    void phaseResolve(Job &j);
    void phaseDownload(Job &j);
    void phasePreflight(Job &j);
    void downloadFull(Job &j);
    void finishDelta(Job &j);
    void onRelease(Job &j, base::Result<Release> rel);
    void acceptManifest(Job &j, const QByteArray &bytes, const QByteArray &sig);
    QString versionRefusal(const Job &j, const Manifest &m);
    void phaseInstall(Job &j);
    QJsonObject holdRecord(const Job &j, const QString &reason, const QDateTime &until, const QJsonObject &old, const HoldRule::Merge &merge) const;
    static QString holdMessage(const QString &version, const QString &reason, const QDateTime &until);
    bool approveNow(const QString &product, const QString &v, QJsonObject p, QString *err);
    bool approveForWindow(const QString &product, const QString &v, QJsonObject p, QString *err);
    bool approveAt(const QString &product, const QString &v, QJsonObject p, const QDateTime &at, QString *err);
    // A copy of what the install worker thread needs: it shares nothing with the engine but the cancel flag.
    struct InstallWork {
        int id;
        QString pkg, sha, from, instDir, dbFile, stateDir, mode;
        AgentConfig cfg;
        std::atomic<bool> *cancel;
    };
    static QString installMode(const QString &from, const Version &target);   // install, upgrade, downgrade or repair
    uds::RunResult runInstall(const InstallWork &w);
    void postToJob(int id, std::function<void(Job &)> f);
    void phaseExternal(Job &j);
    QJsonObject vendorRecord(const QString &product) const;
    QString vendorRollbackRefusal(const QString &product) const;
    static ExternalResult removeVendorInstall(const QJsonObject &old, const std::string &os, const ExternalInstaller::Host &host);
    void forgetVendorInstall(const QString &product);
    QHash<QString, QStringList> m_acceptedLicenses;
    QString externalRefusal(const Artifact &art, const QString &product) const;
    void phaseHealthCheck(Job &j);
    void onInstallDone(int jobId, const uds::RunResult &r);
    void onHealthDone(Job &j, bool ok, const QString &why);
    void finishJob(bool ok, const QString &state, const QString &error);
    void failJob(const QString &phase, const QString &error);
    void progress(Job &j, const QString &phase, double phaseFraction, const QString &detail, const QJsonObject &extra = {});
    void log(const QString &level, const QString &product, const QString &message);
    void pruneCache(const QString &product);
    QJsonObject pending(const QString &product) const;   // the release waiting for approval ({} = none)
    void setPending(const QString &product, const QJsonObject &p);
    // The package is downloaded and verified but must not be installed yet. reason: approval | window | scheduled | rollout | next.
    void holdReady(Job &j, const QString &reason, const QDateTime &until);

    // What the policy says about a product's target (kept from the last time the policy was applied)
    QDateTime publisherNext(const QString &product, const QDateTime &now) const;   // the publisher's floor for the product, or now
    // Why a release may not be installed yet ("" = go ahead), and until when if that is known. In this order:
    //   1. the publisher's schedule (install_at / host-group schedule) is a floor: nothing installs before it;
    //   2. in ask / download-only mode, approval (or the policy's force_after_hours running out);
    //   3. a time the user chose;
    //   4. otherwise the admin's install_schedule, else the maintenance window.
    struct Gate { QString reason; QDateTime until; };
    Gate installGate(const QString &product, const QJsonObject &pending) const;
    bool downloadsBlocked() const;                  // paused, or on a metered connection
    void updatePendingGate(const QString &product, QJsonObject p, const Gate &g);
    void armDueTimer();
    void queueReport(const Job &j, const QString &outcome, const QString &error);
    void flushReports();
    void queueRecord(const QJsonObject &r);   // into the outbox, then a flush on the next turn of the loop
    std::unique_ptr<ReportOutbox> makeOutbox(QNetworkAccessManager *nam);
    // What this machine has and what it is about to do, for the fleet view (sent when it changes, and at least daily)
    void maybeQueueState();
    void maybeQueueTelemetry();   // report.telemetry: scalar facts for the console, at most once per check interval
    QString machineHash() const;
    // report.commands: envelopes from the server's reply; each is verified (publisher key, expiry, serial, target) before it runs
    void handleCommands(const QJsonArray &envelopes);
    void queueCommandResult(const QString &commandId, const QString &outcome, const QString &code);
    QDateTime m_startedAt = QDateTime::currentDateTimeUtc();
    void requestRestart(const QString &product);
    // Self-update hand-off to updraft-swap (see updraft/swap/Swap.h)
    void handOffSelfUpdate(Job &j, const QString &mode);
    bool prepareSwapDir(const swap::SwapDir &dir, QString *err) const;
    swap::SwapPlan swapPlan(const Job &j, const QString &mode) const;
    static bool startSwapHelper(const swap::SwapDir &dir);
    bool swapDirTrusted(const swap::SwapDir &dir);
    void recordSwapCommitted(const swap::SwapPlan &plan, const swap::SwapState &st, const std::optional<QtJob> &job, QtProduct &rec);
    void recordSwapFailed(const swap::SwapPlan &plan, const swap::SwapState &st, const std::optional<QtJob> &job);
    QtState qtState() const;   // m_db in the Qt types this file still uses
    void checkSwap();                                          // on start: hold, confirm, resume or record a self-update
    void pollSwap();
    void confirmSwap();
    void reconcileSwap();
    void cleanupStaleFiles(const QString &product, const InstallLog &oldLog, const InstallLog &newLog);

    AgentConfig m_config;
    std::unique_ptr<QNetworkAccessManager> m_ownNam;
    std::unique_ptr<io::QtHttpClient> m_http;   // on the agent's network manager; shared by the client and the source
    GitHubClient m_client;
    std::unique_ptr<ReleaseSource> m_source;   // GitHub (through m_client) or a static host
    std::unique_ptr<io::Scheduler> m_scheduler; // on this thread's Qt event loop, for the std components below
    DownloadManager m_downloads;
    mutable StateDb m_db;
    std::unique_ptr<ReportOutbox> m_outbox;     // fleet reports, on the same network manager
    io::Timer m_timer;
    io::Timer m_dueTimer;                        // fires when a held release becomes installable (a schedule, a window)
    QHash<QString, PolicyTarget> m_targetInfo;
    QQueue<Spec> m_queue;
    std::unique_ptr<Job> m_job;
    QHash<QString, QString> m_failedTarget;      // product -> version that failed automatically (not retried until a manual action)
    QHash<QString, Resolution> m_lastResolution;
    bool m_paused = false;
    QString m_lastDeferral;
    std::function<QDateTime()> m_now = [] { return QDateTime::currentDateTime(); };
    std::function<bool()> m_metered;
    std::function<void(const QString &)> m_restartHook;
    io::Timer m_selfConfirm;                     // the new agent confirms the swap after it stayed up this long
    io::Timer m_swapPoll;
    bool m_swapHold = false;                     // a self-update is in the helper's hands: run no jobs meanwhile
    bool m_checking = false;
    bool m_started = false;
    QDateTime m_lastCheck;
    QString m_lastCheckError;
};

} // namespace updraft::agent
