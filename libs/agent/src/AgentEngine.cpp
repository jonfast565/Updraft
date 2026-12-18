#include "updraft/agent/AgentEngine.h"
#include "updraft/io/QtHttpClient.h"
#include "updraft/base/Time.h"
#include "updraft/core/Result.h"
#include "updraft/core/QtText.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtTime.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/TelemetryCollector.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/agent/ServiceUnit.h"
#include "updraft/swap/Swap.h"
#include "updraft/core/TrustedPath.h"

#include "updraft/core/Crypto.h"
#include "updraft/core/Platform.h"
#include "updraft/core/Progress.h"
#include "updraft/model/SignedDocument.h"
#include "updraft/package/Delta.h"
#include "updraft/agent/ExternalInstaller.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/uds/StateJournalSink.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QDir>
#include <QFile>
#include <QMetaObject>
#include <QNetworkInformation>
#include <QNetworkReply>
#include <QCoreApplication>
#include <QProcess>
#include <QRandomGenerator>
#include <QStorageInfo>
#include <QThread>

namespace updraft::agent {

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }   // the manifest's std strings, for Qt code
}


namespace {
const Version kAgentVersion(0, 1, 0);

QString sha256OfFile(const QString &path, qint64 *size)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(&f);
    if (size) *size = f.size();
    return QString::fromLatin1(h.result().toHex());
}

constexpr double kPrepareShare = 0.3;   // of the install phase: copying, checking and unpacking the package

// Runs on the worker thread: relays interpreter callbacks to the engine's thread.
struct WorkerHost : uds::Host {
    std::function<void(int, int, const QString &)> onProgress;
    std::function<void(const QString &)> onDetail;
    std::function<void(qint64, qint64, const QString &)> onStep;
    std::atomic<bool> *cancelFlag = nullptr;
    void detail(const QString &l) override { onDetail(l); }
    void progress(int i, int n, const QString &d) override { onProgress(i, n, d); }
    void stepProgress(qint64 done, qint64 total, const QString &item) override { if (onStep) onStep(done, total, item); }
    bool cancelled() override { return cancelFlag && cancelFlag->load(); }
};
} // namespace

struct AgentEngine::Job {
    int id = 0;
    Spec spec;
    QString from;                 // installed version when the job started ("" = none)
    Version target;
    Release release;
    Manifest manifest;
    Artifact artifact;
    QString pkgPath;
    int downloadId = 0;
    QString deltaPath;            // set while a delta (not the full package) is being downloaded
    QString phase = QStringLiteral("resolve");
    // one clock per job: every client shows the same elapsed time and time left
    ProgressClock clock;
    ProgressThrottle throttle{200};   // each progress update is a database write and an IPC broadcast
    QString lastPhase, lastStage;
    uds::OpProgress ops;
    std::atomic<bool> cancel{false};
    QThread *thread = nullptr;
    QProcess *health = nullptr;
};

AgentEngine::AgentEngine(AgentConfig config, QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent),
      m_config(std::move(config)),
      m_ownNam(nam ? nullptr : std::make_unique<QNetworkAccessManager>()),
      m_client(m_config.github, nam ? nam : m_ownNam.get()),
      m_downloads(nam ? nam : m_ownNam.get(), &m_db)
{
    if (m_config.proxy) (nam ? nam : m_ownNam.get())->setProxy(*m_config.proxy);
    m_http = std::make_unique<io::QtHttpClient>(nam ? nam : m_ownNam.get());
    {
        auto o = m_downloads.options();
        o.maxBytesPerSec = m_config.maxBytesPerSec;
        m_downloads.setOptions(o);
    }
    m_metered = [] {
        static const bool loaded = QNetworkInformation::loadDefaultBackend();   // platform backend; may be unavailable
        return loaded && QNetworkInformation::instance() && QNetworkInformation::instance()->isMetered();
    };
    m_source = m_config.source.kind == u"https"
        ? makeHttpSource(m_config.source.url, m_config.source.authorization, m_client.networkAccessManager(), m_config.github.userAgent)
        : makeGitHubSource(m_client, m_config.policyRepo, m_config.policyRef);
    m_downloads.setRequestFactory([this](const QUrl &u) { return m_source->downloadRequest(u); });
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] { if (!m_paused) checkNow(); scheduleNext(); });
    m_dueTimer.setSingleShot(true);
    connect(&m_dueTimer, &QTimer::timeout, this, [this] { reevaluate(); armDueTimer(); });

    connect(&m_downloads, &DownloadManager::progress, this, [this](const DownloadProgress &p) {
        if (!m_job || m_job->downloadId != p.id) return;
        const double f = p.total > 0 ? double(p.received) / double(p.total) : 0;
        QJsonObject extra{{"bytes", double(p.received)}, {"total", double(p.total)}, {"rate", p.bytesPerSec}};
        if (p.bytesPerSec > 0 && p.total > 0) extra["eta"] = double(p.total - p.received) / p.bytesPerSec;
        progress(*m_job, QStringLiteral("download"), f, QStringLiteral("Downloading %1").arg(m_job->artifact.asset), extra);
    });
    connect(&m_downloads, &DownloadManager::finished, this, [this](int id, const QString &) {
        if (!m_job || m_job->downloadId != id || m_job->phase != u"download") return;
        if (!m_job->deltaPath.isEmpty()) { finishDelta(*m_job); return; }
        phasePreflight(*m_job);
    });
    connect(&m_downloads, &DownloadManager::failed, this, [this](int id, const Error &e) {
        if (!m_job || m_job->downloadId != id || m_job->phase != u"download") return;
        if (!m_job->deltaPath.isEmpty()) {   // a delta is only an optimisation: any problem falls back to the full package
            Job &j = *m_job;
            log(QStringLiteral("warn"), j.spec.product, QStringLiteral("delta download failed (%1); downloading the full package").arg(e.message));
            QFile::remove(j.deltaPath);
            j.deltaPath.clear();
            downloadFull(j);
            return;
        }
        failJob(QStringLiteral("download"), e.message);
    });
}

AgentEngine::~AgentEngine()
{
    if (m_job) {
        m_job->cancel = true;
        if (m_job->thread) { m_job->thread->wait(); delete m_job->thread; }
        if (m_job->health) { m_job->health->kill(); m_job->health->waitForFinished(2000); }
    }
}

const ProductConfig *AgentEngine::productConfig(const QString &name) const
{
    for (const ProductConfig &p : m_config.products) if (p.name == name) return &p;
    return nullptr;
}

QString AgentEngine::cachePath(const QString &product, const QString &version) const
{
    return QStringLiteral("%1/cache/%2-%3-%4.upkg").arg(m_config.stateDir, product, version, m_config.platform);
}

void AgentEngine::log(const QString &level, const QString &product, const QString &message)
{
    m_db.addEvent(level, product, message);
    emit event(QStringLiteral("log"), {{"level", level}, {"product", product}, {"message", message}});
}

bool AgentEngine::start(QString *err)
{
    if (m_config.machineId.isEmpty()) m_config.machineId = updraft::machineId();
    if (m_config.platform.isEmpty()) m_config.platform = updraft::currentPlatformId();
    // The state directory holds the package cache, journal backups and the self-update hand-off, all of which this
    // (usually privileged) process later trusts: it must be ours alone.
    QString why;
    if (!makePrivateDir(m_config.stateDir, 0700, &why)) { if (err) *err = QStringLiteral("unsafe state directory: %1").arg(why); return false; }
    if (!QDir().mkpath(m_config.stateDir + QStringLiteral("/cache"))) { if (err) *err = QStringLiteral("cannot create %1").arg(m_config.stateDir); return false; }
    if (!m_db.open(dbPath())) { if (err) *err = m_db.lastError(); return false; }
    for (const ProductConfig &p : m_config.products) {
        if (m_db.product(p.name)) continue;
        ProductRecord r;
        r.name = p.name;
        r.channel = p.channel;
        r.installDir = p.installDir;
        m_db.upsertProduct(r);
    }
    recoverInterrupted();
    m_started = true;
    for (const ProductConfig &p : m_config.products) {
        const QString bad = m_db.setting(QStringLiteral("self.bad.") + p.name).toString();
        if (p.self && !bad.isEmpty()) m_failedTarget.insert(p.name, bad);   // an automatic self-rollback is not retried on its own
    }
    checkSwap();
    m_timer.start(m_config.startupDelayMs);
    armDueTimer();   // something may have been waiting for a time when the agent last stopped
    return true;
}

void AgentEngine::requestRestart(const QString &product)
{
    emit event(QStringLiteral("restartPending"), {{"product", product}});
    if (m_restartHook) m_restartHook(product);
}

// ---------------------------------------------------------------- self-update hand-off

void AgentEngine::handOffSelfUpdate(Job &j, const QString &mode)
{
    using namespace swap;
    const ProductConfig *pc = productConfig(j.spec.product);
    const SwapDir dir(SwapDir::forStateDir(m_config.stateDir));
    if (const auto st = dir.readState(); st && !isTerminal(st->phase)) { failJob(QStringLiteral("install"), QStringLiteral("a self-update is already in progress")); return; }
    QDir(dir.path).removeRecursively();
    QString why;
    if (!makePrivateDir(dir.path, 0700, &why)) { failJob(QStringLiteral("install"), why); return; }
#ifdef Q_OS_WIN
    const QString exe = QStringLiteral("/updraft-swap.exe");
#else
    const QString exe = QStringLiteral("/updraft-swap");
#endif
    const QString helper = m_config.swapHelper.isEmpty() ? QCoreApplication::applicationDirPath() + exe : m_config.swapHelper;
    // The helper runs from the state directory, never from the directory it is about to replace.
    if (!QFile::copy(helper, dir.helperCopy())) { failJob(QStringLiteral("install"), QStringLiteral("cannot copy the self-update helper %1").arg(helper)); return; }
    QFile::setPermissions(dir.helperCopy(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    SwapPlan plan;
    plan.product = j.spec.product;
    plan.package = j.pkgPath;
    plan.sha256 = q(j.artifact.sha256);
    plan.instDir = pc->installDir;
    plan.from = j.from;
    plan.to = j.spec.version;
    plan.mode = mode;
    plan.agentPid = m_config.selfAgentPid == 0 ? QCoreApplication::applicationPid() : std::max<qint64>(0, m_config.selfAgentPid);
    plan.restartCommand = m_config.selfRestartCommand.isEmpty() ? defaultRestartCommand(m_config.scope) : m_config.selfRestartCommand;
    plan.stopCommand = m_config.selfStopCommand.isEmpty() ? defaultStopCommand(m_config.scope) : m_config.selfStopCommand;
    plan.confirmTimeoutMs = pc->selfSwapTimeoutMs;
    plan.system = m_config.system;
    plan.allowForeignTarget = m_config.allowForeignTarget;
    QString err;
    if (!dir.writePlan(plan, &err) || !dir.writeState(SwapState{}, &err)) { QDir(dir.path).removeRecursively(); failJob(QStringLiteral("install"), err); return; }
    if (!QProcess::startDetached(dir.helperCopy(), {QStringLiteral("--dir"), dir.path}, dir.path)) {
        QDir(dir.path).removeRecursively();
        failJob(QStringLiteral("install"), QStringLiteral("cannot start the self-update helper"));
        return;
    }
    m_db.updateJob(j.id, QStringLiteral("handedoff"), QStringLiteral("install"), 0.5, {});
    log(QStringLiteral("info"), j.spec.product, QStringLiteral("handing %1 -> %2 to updraft-swap; restarting").arg(j.from, j.spec.version));
    const QString product = j.spec.product;
    m_job.reset();
    m_swapHold = true;
    emit event(QStringLiteral("stateChanged"), status());
    requestRestart(product);
    if (!busy()) emit idle();
}

void AgentEngine::checkSwap()
{
    using namespace swap;
    const SwapDir dir(SwapDir::forStateDir(m_config.stateDir));
    if (!dir.exists()) return;
    QString err;
    // Never run a helper, or follow a plan, that someone else could have put there.
    for (const QString &p : {dir.path, dir.plan(), dir.state(), dir.helperCopy()}) {
        if (QFileInfo::exists(p) && !isTrustedPath(p, &err)) {
            log(QStringLiteral("error"), {}, QStringLiteral("ignoring the self-update in %1: %2").arg(dir.path, err));
            return;
        }
    }
    auto st = dir.readState();
    const auto plan = dir.readPlan(&err);
    if (!st || !plan) {
        log(QStringLiteral("error"), {}, QStringLiteral("unreadable self-update state in %1 (%2); discarding it").arg(dir.path, err));
        QDir(dir.path).removeRecursively();
        return;
    }
    if (isTerminal(st->phase)) { reconcileSwap(); return; }
    if (!processAlive(st->helperPid)) {
        if (st->phase == Phase::Planned || st->phase == Phase::Waiting) {
            // The helper never got to change anything.
            st->phase = Phase::Failed;
            st->error = QStringLiteral("the self-update helper stopped before installing; nothing was changed");
            dir.writeState(*st, nullptr);
            reconcileSwap();
            return;
        }
        // It died mid-swap: start it again; it resumes from the recorded phase (rolling back or re-confirming).
        log(QStringLiteral("warn"), plan->product, QStringLiteral("the self-update helper stopped in phase %1; resuming it").arg(phaseName(st->phase)));
        if (!QProcess::startDetached(dir.helperCopy(), {QStringLiteral("--dir"), dir.path}, dir.path))
            log(QStringLiteral("error"), plan->product, QStringLiteral("cannot restart %1: run it by hand with --dir %2").arg(dir.helperCopy(), dir.path));
    }
    m_swapHold = true;
    // Only a process that *started* while the helper waits for confirmation is the new version. One that the service
    // manager restarted earlier (during the install) is the old binary and must never confirm.
    if (st->phase == Phase::Starting) {
        const ProductConfig *pc = productConfig(plan->product);
        m_selfConfirm.setSingleShot(true);
        connect(&m_selfConfirm, &QTimer::timeout, this, &AgentEngine::confirmSwap, Qt::UniqueConnection);
        m_selfConfirm.start(pc ? pc->selfConfirmMs : 30000);
    }
    connect(&m_swapPoll, &QTimer::timeout, this, &AgentEngine::pollSwap, Qt::UniqueConnection);
    m_swapPoll.start(250);
}

void AgentEngine::confirmSwap()
{
    QFile f(swap::SwapDir(swap::SwapDir::forStateDir(m_config.stateDir)).confirmed());
    if (f.open(QIODevice::WriteOnly)) f.write(QByteArray::number(QCoreApplication::applicationPid()));
    log(QStringLiteral("info"), {}, QStringLiteral("this version stayed up: confirming the self-update"));
}

void AgentEngine::pollSwap()
{
    const swap::SwapDir dir(swap::SwapDir::forStateDir(m_config.stateDir));
    const auto st = dir.readState();
    if (st && !swap::isTerminal(st->phase)) return;
    m_swapPoll.stop();
    m_selfConfirm.stop();
    reconcileSwap();
}

// Records the outcome of a finished swap in the database, then forgets the swap directory.
void AgentEngine::reconcileSwap()
{
    using namespace swap;
    const SwapDir dir(SwapDir::forStateDir(m_config.stateDir));
    const auto st = dir.readState();
    const auto plan = dir.readPlan(nullptr);
    m_swapHold = false;
    if (!st || !plan) { QDir(dir.path).removeRecursively(); return; }
    const QString product = plan->product;
    std::optional<JobRecord> job;
    for (const JobRecord &j : m_db.jobsInState(QStringLiteral("handedoff")))
        if (j.product == product && j.toVer == plan->to) job = j;
    ProductRecord rec = m_db.product(product).value_or(ProductRecord{});
    rec.name = product;
    rec.state = QStringLiteral("idle");
    if (st->phase == Phase::Committed) {
        const QList<InstallLogEntry> oldLog = plan->from.isEmpty() ? QList<InstallLogEntry>() : m_db.installLog(product, plan->from);
        m_db.replaceInstallLog(product, plan->to, st->installLog);
        if (!plan->from.isEmpty() && plan->from != plan->to) {
            cleanupStaleFiles(product, oldLog, st->installLog);
            m_db.clearInstallLog(product, plan->from);
            rec.previousVersion = plan->from;
        }
        rec.installedVersion = plan->to;
        m_db.setSetting(QStringLiteral("self.bad.") + product, QString());
        m_failedTarget.remove(product);
        if (job) m_db.updateJob(job->id, QStringLiteral("succeeded"), QStringLiteral("done"), 1.0, {});
        log(QStringLiteral("info"), product, QStringLiteral("self-update to %1 confirmed").arg(plan->to));
        emit event(QStringLiteral("selfUpdateConfirmed"), {{"product", product}, {"version", plan->to}});
    } else {
        const bool rolledBack = st->phase == Phase::RolledBack;
        if (rolledBack) {
            // An automatic retry would only loop: remember the bad version across restarts until someone asks for it.
            m_db.setSetting(QStringLiteral("self.bad.") + product, plan->to);
            m_failedTarget.insert(product, plan->to);
        }
        if (job) m_db.updateJob(job->id, rolledBack ? QStringLiteral("rolledback") : QStringLiteral("failed"), QStringLiteral("install"), 0, st->error);
        log(QStringLiteral("error"), product, QStringLiteral("self-update to %1 %2: %3").arg(plan->to, rolledBack ? QStringLiteral("was rolled back") : QStringLiteral("failed"), st->error));
        emit event(QStringLiteral("selfUpdateFailed"), {{"product", product}, {"version", plan->to}, {"error", st->error}});
    }
    for (const QString &w : st->warnings) log(QStringLiteral("warn"), product, w);
    m_db.upsertProduct(rec);
    QDir(dir.path).removeRecursively();
    emit event(QStringLiteral("stateChanged"), status());
    if (m_started) pump();
}

void AgentEngine::scheduleNext()
{
    double base = m_config.checkIntervalMinutes * 60000.0;
    // Waiting for an unmetered network: look again soon rather than a whole interval later. (A maintenance window or a
    // schedule needs no network: the due timer wakes the agent when it opens.)
    if (const QString d = deferralReason(); d == u"metered connection") base = std::min(base, 15 * 60000.0);
    const double j = m_config.jitterPercent / 100.0;
    const double factor = 1.0 + (QRandomGenerator::global()->generateDouble() * 2 - 1) * j;
    m_timer.start(int(std::min<double>(base * factor, 2.0e9)));
}

void AgentEngine::recoverInterrupted()
{
    for (const JobRecord &j : m_db.jobsInState(QStringLiteral("running"))) {
        const QString backup = uds::Journal::backupDirFor(m_config.stateDir, j.id);
        const uds::RollbackReport rep = uds::recoverJob(&m_db, j.id, backup);
        m_db.updateJob(j.id, rep.ok ? QStringLiteral("rolledback") : QStringLiteral("failed"), QStringLiteral("recovered"), 0,
                       rep.ok ? QStringLiteral("interrupted by a restart; changes were rolled back") : rep.warnings.join(QStringLiteral("; ")));
        if (rep.ok) { m_db.clearJournal(j.id); QDir(backup).removeRecursively(); }
        log(rep.ok ? QStringLiteral("warn") : QStringLiteral("error"), j.product,
            QStringLiteral("job %1 (%2 -> %3) was interrupted; %4").arg(j.id).arg(j.fromVer, j.toVer, rep.ok ? QStringLiteral("rolled back") : QStringLiteral("rollback incomplete: ") + rep.warnings.join(u';')));
    }
}

void AgentEngine::setPaused(bool p)
{
    m_paused = p;
    emit event(QStringLiteral("stateChanged"), status());
}

// ---------------------------------------------------------------- policy

void AgentEngine::checkNow()
{
    if (m_checking || !m_started || m_swapHold) return;
    m_checking = true;
    m_lastCheckError.clear();
    emit event(QStringLiteral("checkStarted"), {});
    auto finishCheck = [this] {
        flushReports();   // anything queued while the server was unreachable
        m_checking = false;
        m_lastCheck = QDateTime::currentDateTimeUtc();
        emit event(QStringLiteral("stateChanged"), status());
        pump();
        if (!busy()) emit idle();
    };
    auto useStored = [this, finishCheck] {
        const auto stored = Policy::fromJson(QtBytes::view(m_db.currentPolicyJson()));
        if (stored) applyPolicy(*stored);
        finishCheck();
    };
    const QByteArray etag = m_db.setting(QStringLiteral("policy.etag")).toByteArray();
    m_source->fetchPolicyFile(m_config.policyPath, m_db.currentPolicyJson().isEmpty() ? QByteArray() : etag,
        [this, finishCheck, useStored](Result<FetchedFile> doc) {
            if (!doc.ok()) {
                m_lastCheckError = doc.error().message;
                log(QStringLiteral("warn"), {}, QStringLiteral("policy check failed: %1").arg(doc.error().message));
                finishCheck();
                return;
            }
            if (doc->notModified) { useStored(); return; }
            const QByteArray bytes = doc->bytes, newEtag = doc->etag;
            m_source->fetchPolicyFile(m_config.policyPath + QStringLiteral(".sig"), {},
                [this, bytes, newEtag, finishCheck, useStored](Result<FetchedFile> sig) {
                    if (!sig.ok()) {
                        m_lastCheckError = QStringLiteral("policy signature unavailable: %1").arg(sig.error().message);
                        log(QStringLiteral("error"), {}, m_lastCheckError);
                        finishCheck();
                        return;
                    }
                    const QString bad = QtBytes::text(SignedDocument::verify(QtBytes::view(bytes), QtBytes::view(sig->bytes), QtBytes::view(m_config.publicKey)));
                    if (!bad.isEmpty()) {
                        m_lastCheckError = QStringLiteral("policy rejected: %1").arg(bad);
                        log(QStringLiteral("error"), {}, m_lastCheckError);
                        finishCheck();       // never fall back to unverified content; keep working with the last good policy
                        return;
                    }
                    std::string perr;
                    const auto policy = Policy::fromJson(QtBytes::view(bytes), &perr);
                    if (!policy) {
                        m_lastCheckError = QStringLiteral("policy is invalid: %1").arg(q(perr));
                        log(QStringLiteral("error"), {}, m_lastCheckError);
                        finishCheck();
                        return;
                    }
                    switch (m_db.storePolicy(policy->serial, bytes, QString::fromLatin1(newEtag))) {
                    case StateDb::PolicyStore::Stored:
                        m_db.setSetting(QStringLiteral("policy.etag"), newEtag);
                        log(QStringLiteral("info"), {}, QStringLiteral("policy serial %1 accepted").arg(policy->serial));
                        emit event(QStringLiteral("policyUpdated"), {{"serial", double(policy->serial)}});
                        applyPolicy(*policy);
                        finishCheck();
                        break;
                    case StateDb::PolicyStore::Unchanged:
                        m_db.setSetting(QStringLiteral("policy.etag"), newEtag);
                        applyPolicy(*policy);
                        finishCheck();
                        break;
                    case StateDb::PolicyStore::RejectedOlder:
                        m_lastCheckError = QStringLiteral("policy serial %1 is older than the one already applied: ignored (rollback attack?)").arg(policy->serial);
                        log(QStringLiteral("error"), {}, m_lastCheckError);
                        useStored();
                        break;
                    case StateDb::PolicyStore::RejectedConflict:
                        m_lastCheckError = QStringLiteral("policy serial %1 changed content without a new serial: ignored").arg(policy->serial);
                        log(QStringLiteral("error"), {}, m_lastCheckError);
                        useStored();
                        break;
                    default:
                        m_lastCheckError = QStringLiteral("cannot store the policy: %1").arg(m_db.lastError());
                        finishCheck();
                    }
                });
        });
}

QString AgentEngine::deferralReason() const
{
    if (m_paused) return QStringLiteral("paused");
    if (!m_config.maintenanceWindow.contains(QtTime::toStd(m_now()))) return QStringLiteral("outside the maintenance window");
    if (m_config.deferOnMetered && m_metered && m_metered()) return QStringLiteral("metered connection");
    return {};
}

bool AgentEngine::downloadsBlocked() const
{
    return m_paused || (m_config.deferOnMetered && m_metered && m_metered());
}

QDateTime AgentEngine::TargetInfo::nextAllowedByPublisher(const QDateTime &now) const
{
    base::TimePoint t = QtTime::toStd(now);
    for (int i = 0; i < 4; ++i) {
        bool all = true;
        for (const InstallSchedule &sch : publisher)
            if (!sch.allows(t)) { t = sch.nextAllowed(t); all = false; }
        if (all) break;
    }
    return t == QtTime::toStd(now) ? now : QtTime::fromStd(t);
}

AgentEngine::Gate AgentEngine::installGate(const QString &product, const QJsonObject &p) const
{
    const ProductConfig *pc = productConfig(product);
    const QDateTime now = m_now();
    const TargetInfo ti = m_targetInfo.value(product);
    // 1. the publisher's floor
    if (const QDateTime t = ti.nextAllowedByPublisher(now); t > now) return {QStringLiteral("scheduled"), t};
    // 2. approval
    const bool approved = p.value(u"approved").toBool();
    if (installModeFor(product) != u"auto" && !approved) {
        const QDateTime since = QDateTime::fromString(p.value(u"since").toString(), Qt::ISODate);
        if (ti.forceAfterHours < 0 || !since.isValid()) return {QStringLiteral("approval"), {}};
        QDateTime base = since;
        if (ti.floor && *ti.floor > base) base = *ti.floor;   // the clock starts when the publisher lets it install
        const QDateTime deadline = base.addSecs(qint64(ti.forceAfterHours) * 3600);
        if (deadline > now) return {QStringLiteral("approval"), deadline};
        // forced: falls through to the window below
    } else if (approved) {
        // 3. the time the user chose
        const QDateTime at = QDateTime::fromString(p.value(u"when").toString(), Qt::ISODate);
        if (at.isValid()) return at > now ? Gate{QStringLiteral("scheduled"), at} : Gate{};
    }
    // 4. the admin's slot, else the maintenance window
    const InstallSchedule &admin = pc && !pc->installSchedule.empty() ? pc->installSchedule : m_config.installSchedule;
    const base::TimePoint stdNow = QtTime::toStd(now);
    if (!admin.empty()) return admin.allows(stdNow) ? Gate{} : Gate{QStringLiteral("scheduled"), QtTime::fromStd(admin.nextAllowed(stdNow))};
    if (!m_config.maintenanceWindow.contains(stdNow)) return {QStringLiteral("window"), QtTime::fromStd(m_config.maintenanceWindow.nextStart(stdNow))};
    return {};
}

// The held release's reason or time changed (a schedule passed, the rollout reached this machine): remember it and tell the UI.
void AgentEngine::updatePendingGate(const QString &product, QJsonObject p, const Gate &g)
{
    const QString oldReason = p.value(u"reason").toString();
    const QString oldAt = p.value(u"installAt").toString();
    const QString at = g.until.isValid() ? g.until.toString(Qt::ISODate) : QString();
    if (oldReason == g.reason && oldAt == at) return;
    p["reason"] = g.reason;
    if (at.isEmpty()) p.remove(u"installAt"); else p["installAt"] = at;
    setPending(product, p);
    ProductRecord rec = m_db.product(product).value_or(ProductRecord{});
    rec.name = product;
    rec.state = g.reason == u"approval" ? QStringLiteral("awaiting-approval") : QStringLiteral("ready");
    m_db.upsertProduct(rec);
    if (g.reason == u"approval" && oldReason != u"approval") {
        // a package fetched ahead of time just became this machine's target and now asks: this is the moment to tell the user
        QJsonObject ev = p;
        ev["product"] = product;
        ev["notify"] = installModeFor(product) == u"ask";
        emit event(QStringLiteral("approvalNeeded"), ev);
    }
    emit event(QStringLiteral("stateChanged"), status());
}

void AgentEngine::armDueTimer()
{
    m_dueTimer.stop();
    if (!m_started) return;
    QDateTime next;
    for (const ProductConfig &pc : m_config.products) {
        const QDateTime d = QDateTime::fromString(pending(pc.name).value(u"installAt").toString(), Qt::ISODate);
        if (d.isValid() && (!next.isValid() || d < next)) next = d;
    }
    if (!next.isValid()) return;
    // a little late rather than a little early (a timer that fires just before the time would find nothing to do);
    // at most 6 hours ahead, so a clock change or a sleep never leaves it far off: it is recomputed on every wake
    const qint64 ms = std::clamp<qint64>(m_now().msecsTo(next) + 1000, 1000, 6 * 3600 * 1000);
    m_dueTimer.start(int(ms));
}

void AgentEngine::reevaluate()
{
    if (!m_started || m_checking || m_swapHold) return;
    const auto stored = Policy::fromJson(QtBytes::view(m_db.currentPolicyJson()));
    if (stored) applyPolicy(*stored);
}

void AgentEngine::applyPolicy(const Policy &policy)
{
    const QString deferral = deferralReason();
    if (!deferral.isEmpty() && deferral != u"paused" && deferral != m_lastDeferral) log(QStringLiteral("info"), {}, QStringLiteral("automatic installs deferred: %1").arg(deferral));
    m_lastDeferral = deferral;
    const bool blocked = downloadsBlocked();
    auto jobFor = [this](const QString &product) {
        if (m_job && m_job->spec.product == product) return true;
        for (const Spec &q : std::as_const(m_queue)) if (q.product == product) return true;
        return false;
    };
    for (const ProductConfig &pc : m_config.products) {
        const auto rec = m_db.product(pc.name);
        ResolveContext ctx;
        ctx.product = pc.name.toStdString();
        ctx.channel = (rec && !rec->channel.isEmpty() ? rec->channel : pc.channel).toStdString();
        ctx.platform = m_config.platform.toStdString();
        ctx.machineId = m_config.machineId.toStdString();
        for (const QString &g : m_config.hostGroups) ctx.hostGroups.push_back(g.toStdString());
        if (rec && !rec->installedVersion.isEmpty()) ctx.installed = base::Version::parse(rec->installedVersion.toStdString());
        const Resolution res = policy.resolve(ctx);
        m_lastResolution.insert(pc.name, res);
        if (res.action == Resolution::Action::Blocked) log(QStringLiteral("warn"), pc.name, QStringLiteral("blocked: %1").arg(q(res.reason)));

        // what the policy says about when this product may install, and about versions to fetch ahead of time
        TargetInfo ti;
        const ChannelTarget *ct = nullptr;
        const ProductPolicy *pp = nullptr;
        if ((pp = policy.product(ctx.product))) {
            if (const auto cit = pp->channels.find(ctx.channel); cit != pp->channels.end()) ct = &cit->second;
            for (const std::string &g : ctx.hostGroups)
                if (const auto sit = pp->schedules.find("host-group:" + g); sit != pp->schedules.end()) ti.publisher << sit->second;
        }
        if (ct && res.target && ct->version == *res.target) {
            ti.forceAfterHours = ct->forceAfterHours;
            if (ct->installAt) { ti.floor = QtTime::fromStd(*ct->installAt); InstallSchedule s; s.notBefore = *ct->installAt; ti.publisher << s; }
        }
        m_targetInfo.insert(pc.name, ti);

        QSet<QString> wanted;          // versions that may keep waiting for this machine
        bool enqueued = false;
        QString kind;
        if (res.target) {
            switch (res.action) {
            case Resolution::Action::Install: kind = QStringLiteral("install"); break;
            case Resolution::Action::Upgrade: kind = QStringLiteral("update"); break;
            case Resolution::Action::Downgrade: kind = QStringLiteral("rollback"); break;
            default: break;
            }
        }
        const QString v = res.target ? q(res.target->toString()) : QString();
        if (!kind.isEmpty() && m_failedTarget.value(pc.name) != v) {   // failed before: wait for a manual action or a new target
            if (pc.self || kind == u"rollback") {
                // the agent's own package and moves off a recalled version are never held, only deferred
                if (deferral.isEmpty()) { QString err; enqueued = enqueue(Spec{pc.name, v, kind, true}, &err); }
            } else {
                wanted.insert(v);
                if (!blocked && m_db.setting(QStringLiteral("skip.") + pc.name).toString() != v) {
                    Spec spec{pc.name, v, kind, true};
                    spec.forceAfterHours = ti.forceAfterHours;
                    QJsonObject p = pending(pc.name);
                    bool go = true;
                    if (p.value(u"version").toString() == v) {
                        // already downloaded: either fetched ahead of time (it is now this machine's target) or waiting
                        const QString oldReason = p.value(u"reason").toString();
                        if (oldReason == u"rollout" || oldReason == u"next") {
                            p["since"] = m_now().toString(Qt::ISODate);   // the grace period starts when it can first be installed here
                            p["reason"] = QString();
                        }
                        if (p.value(u"reason").toString() == u"attended") go = false;   // waits for the user; nothing to retry
                        const Gate g = installGate(pc.name, p);
                        if (!go) {
                        } else if (!g.reason.isEmpty()) {
                            go = false;
                            updatePendingGate(pc.name, p, g);
                        } else {
                            if (!p.value(u"approved").toBool() && installModeFor(pc.name) != u"auto")
                                log(QStringLiteral("info"), pc.name, QStringLiteral("installing %1 without approval: the publisher requires it after %2 hours").arg(v).arg(ti.forceAfterHours));
                            spec.approved = true;   // released: nothing holds it any more
                        }
                    }
                    if (go) { QString err; enqueued = enqueue(spec, &err); }
                }
            }
        }

        // Fetch ahead of time: a version that is not (yet) this machine's target
        if (!pc.self && ct && pp) {
            std::optional<base::Version> pre;
            QString why;
            auto fits = [&](const base::Version &c) {
                return !pp->isRecalled(c) && (!ctx.installed || *ctx.installed < c) && (!res.target || *res.target != c) && m_failedTarget.value(pc.name) != q(c.toString());
            };
            if (ct->next && fits(*ct->next)) { pre = ct->next; why = QStringLiteral("next"); }
            else if (ct->predownload && fits(ct->version) && (!res.target || res.reason.rfind("outside staged rollout", 0) == 0)) { pre = ct->version; why = QStringLiteral("rollout"); }
            if (pre) {
                const QString pv = q(pre->toString());
                wanted.insert(pv);
                QJsonObject p = pending(pc.name);
                const QString pr = p.value(u"reason").toString();
                if (p.value(u"version").toString() == pv) {
                    if (pr != why && (pr == u"rollout" || pr == u"next")) { p["reason"] = why; setPending(pc.name, p); }
                } else if (!blocked && !enqueued && !jobFor(pc.name) && m_db.setting(QStringLiteral("skip.") + pc.name).toString() != pv &&
                           (p.isEmpty() || pr == u"rollout" || pr == u"next")) {
                    Spec spec{pc.name, pv, QStringLiteral("update"), true};
                    spec.prestage = why;
                    QString err;
                    enqueue(spec, &err);
                }
            }
        }

        // Something held for a version this machine no longer wants (recalled, retargeted, skipped): let it go
        if (const QJsonObject p = pending(pc.name); !p.isEmpty() && !wanted.contains(p.value(u"version").toString())) {
            setPending(pc.name, {});
            ProductRecord r = m_db.product(pc.name).value_or(ProductRecord{});
            r.name = pc.name;
            if (r.state == u"awaiting-approval" || r.state == u"ready") r.state = QStringLiteral("idle");
            m_db.upsertProduct(r);
            pruneCache(pc.name);
            emit event(QStringLiteral("stateChanged"), status());
        }
    }
    armDueTimer();
    maybeQueueState();
}

// ---------------------------------------------------------------- queue

bool AgentEngine::enqueue(const Spec &spec, QString *err)
{
    if (!productConfig(spec.product)) { if (err) *err = QStringLiteral("unknown product '%1'").arg(spec.product); return false; }
    if (!Version::parse(spec.version)) { if (err) *err = QStringLiteral("'%1' is not a valid version").arg(spec.version); return false; }
    if (m_job && m_job->spec.product == spec.product && m_job->spec.version == spec.version) return true;   // already running
    for (const Spec &q : std::as_const(m_queue)) if (q.product == spec.product && q.version == spec.version) return true;
    m_queue.enqueue(spec);
    pump();
    return true;
}

bool AgentEngine::install(const QString &product, const QString &version, QString *err)
{
    const auto rec = m_db.product(product);
    const auto target = Version::parse(version);
    if (!target) { if (err) *err = QStringLiteral("'%1' is not a valid version").arg(version); return false; }
    if (const QString why = refusedByPolicy(product, *target); !why.isEmpty()) { if (err) *err = why; return false; }
    m_failedTarget.remove(product);   // an explicit request overrides the failure back-off
    m_db.setSetting(QStringLiteral("self.bad.") + product, QString());
    QString kind = QStringLiteral("install");
    if (rec && !rec->installedVersion.isEmpty()) {
        const auto cur = Version::parse(rec->installedVersion);
        kind = cur && *target < *cur ? QStringLiteral("rollback") : QStringLiteral("update");
    }
    return enqueue({product, target->toString(), kind, false}, err);
}

bool AgentEngine::rollback(const QString &product, const QString &version, QString *err)
{
    QString v = version;
    if (v.isEmpty()) {
        const auto rec = m_db.product(product);
        if (!rec || rec->previousVersion.isEmpty()) { if (err) *err = QStringLiteral("no previous version recorded for '%1'").arg(product); return false; }
        v = rec->previousVersion;
    }
    const auto target = Version::parse(v);
    if (!target) { if (err) *err = QStringLiteral("'%1' is not a valid version").arg(v); return false; }
    // An explicit target must be older; with none, "rollback" undoes the last change (after a downgrade that is newer).
    if (const auto rec = m_db.product(product); !version.isEmpty() && rec && !rec->installedVersion.isEmpty()) {
        if (const auto cur = Version::parse(rec->installedVersion); cur && !(*target < *cur)) {
            if (err) *err = QStringLiteral("%1 is not older than the installed %2: use install").arg(v, rec->installedVersion);
            return false;
        }
    }
    if (const QString why = refusedByPolicy(product, *target); !why.isEmpty()) { if (err) *err = why; return false; }
    if (const QString why = vendorRollbackRefusal(product); !why.isEmpty()) { if (err) *err = why; return false; }
    m_failedTarget.remove(product);
    m_db.setSetting(QStringLiteral("self.bad.") + product, QString());
    return enqueue({product, v, QStringLiteral("rollback"), false}, err);
}

// Manual installs and rollbacks may go anywhere except to a version the (signature-checked, stored) policy recalled.
QString AgentEngine::refusedByPolicy(const QString &product, const Version &v) const
{
    const auto policy = Policy::fromJson(QtBytes::view(m_db.currentPolicyJson()));
    if (!policy) return {};
    const ProductPolicy *pp = policy->product(product.toStdString());
    if (pp && pp->isRecalled(v.std())) return QStringLiteral("%1 %2 was recalled by the policy").arg(product, v.toString());
    return {};
}

QString AgentEngine::undoRefusal(const QString &product, const QString &from, const Version &to) const
{
    if (m_config.undoWindowHours <= 0) return QStringLiteral("undo without consent is turned off on this machine (undo_window_hours is 0)");
    const auto rec = m_db.product(product);
    const auto prev = rec ? Version::parse(rec->previousVersion) : std::nullopt;
    if (!rec || rec->installedVersion != from || !prev || *prev != to)
        return QStringLiteral("%1 is not the version installed before %2").arg(to.toString(), from);
    if (m_db.setting(QStringLiteral("undo.allowed.") + product).toString() != u"1")
        return QStringLiteral("the %1 release does not allow going back (published with --no-undo), or it is unknown whether it does").arg(from);
    const QDateTime at = m_db.lastInstalled(product, from);
    if (!at.isValid()) return QStringLiteral("when %1 was installed is not known").arg(from);
    const qint64 hours = at.secsTo(QDateTime::currentDateTimeUtc()) / 3600;
    if (at.secsTo(QDateTime::currentDateTimeUtc()) >= qint64(m_config.undoWindowHours) * 3600)
        return QStringLiteral("%1 was installed %2 hours ago, more than the %3 hours an update can be undone in").arg(from).arg(hours).arg(m_config.undoWindowHours);
    return {};
}

bool AgentEngine::cancel(int jobId)
{
    if (!m_job || m_job->id != jobId) return false;
    m_job->cancel = true;
    if (m_job->phase == u"download") {
        m_downloads.cancel(m_job->downloadId);
        failJob(QStringLiteral("download"), QStringLiteral("cancelled"));
    }
    return true;
}

void AgentEngine::pump()
{
    if (m_job || m_queue.isEmpty() || m_swapHold) return;
    m_job = std::make_unique<Job>();
    m_job->spec = m_queue.dequeue();
    const auto rec = m_db.product(m_job->spec.product);
    m_job->from = rec ? rec->installedVersion : QString();
    m_job->target = *Version::parse(m_job->spec.version);
    m_job->id = m_db.createJob(m_job->spec.product, m_job->spec.kind, m_job->from, m_job->spec.version);
    m_job->clock.restart();
    m_job->clock.seedTotalSeconds(m_db.typicalJobSeconds(m_job->spec.product));
    log(QStringLiteral("info"), m_job->spec.product, QStringLiteral("%1 %2 -> %3 started%4").arg(m_job->spec.kind, m_job->from.isEmpty() ? QStringLiteral("(none)") : m_job->from, m_job->spec.version, m_job->spec.automatic ? QStringLiteral(" (policy)") : QStringLiteral(" (manual)")));
    ProductRecord r = rec.value_or(ProductRecord{});
    r.name = m_job->spec.product;
    r.state = QStringLiteral("updating");
    m_db.upsertProduct(r);
    emit event(QStringLiteral("stateChanged"), status());
    phaseResolve(*m_job);
}

// ---------------------------------------------------------------- phases

void AgentEngine::progress(Job &j, const QString &phase, double f, const QString &detail, const QJsonObject &extra)
{
    j.phase = phase == u"download" || phase == u"install" || phase == u"resolve" ? phase : j.phase;
    static const QHash<QString, QPair<double, double>> range = {
        {"resolve", {0.0, 0.05}}, {"download", {0.05, 0.55}}, {"preflight", {0.55, 0.6}}, {"install", {0.6, 0.95}}, {"health", {0.95, 1.0}}};
    const auto r = range.value(phase, {0.0, 1.0});
    const double shown = j.clock.update(r.first + (r.second - r.first) * std::clamp(f, 0.0, 1.0));
    // always passed on: a new phase, a new preparation stage (copying / checking / unpacking), the end of a phase
    const QString stage = extra.value("stage").toString();
    const bool force = phase != j.lastPhase || f >= 1 || (!stage.isEmpty() && stage != j.lastStage);
    j.lastPhase = phase;
    if (!stage.isEmpty()) j.lastStage = stage;
    if (!j.throttle.due(force)) return;
    const double overall = shown;
    m_db.updateJob(j.id, QStringLiteral("running"), phase, overall);
    QJsonObject p = extra;
    p["phaseProgress"] = std::clamp(f, 0.0, 1.0);
    p["elapsed"] = j.clock.elapsedMs() / 1000.0;
    p["remaining"] = j.clock.remainingSeconds();
    p["job"] = j.id;
    p["product"] = j.spec.product;
    p["kind"] = j.spec.kind;
    p["version"] = j.spec.version;
    p["phase"] = phase;
    p["progress"] = overall;
    p["detail"] = detail;
    emit event(QStringLiteral("jobProgress"), p);
}

void AgentEngine::phaseResolve(Job &j)
{
    const ProductConfig *pc = productConfig(j.spec.product);
    const int id = j.id;
    progress(j, QStringLiteral("resolve"), 0, QStringLiteral("Looking up release %1").arg(j.spec.version));
    m_source->releaseByTag(pc->name, pc->repo, pc->tagPrefix + j.spec.version, [this, id, pc](Result<Release> rel) {
        if (!m_job || m_job->id != id) return;
        Job &j = *m_job;
        if (!rel.ok()) { failJob(QStringLiteral("resolve"), rel.error().message); return; }
        j.release = *rel;
        const ReleaseAsset *ma = j.release.asset(QStringLiteral("manifest.json"));
        const ReleaseAsset *sa = j.release.asset(QStringLiteral("manifest.json.sig"));
        if (!ma || !sa) { failJob(QStringLiteral("resolve"), QStringLiteral("release has no signed manifest")); return; }
        m_source->fetchAsset(*ma, [this, id, sa](Result<QByteArray> mb) {
            if (!m_job || m_job->id != id) return;
            if (!mb.ok()) { failJob(QStringLiteral("resolve"), mb.error().message); return; }
            const QByteArray manifestBytes = *mb;
            m_source->fetchAsset(*sa, [this, id, manifestBytes](Result<QByteArray> sb) {
                if (!m_job || m_job->id != id) return;
                Job &j = *m_job;
                if (!sb.ok()) { failJob(QStringLiteral("resolve"), sb.error().message); return; }
                const QString bad = QtBytes::text(SignedDocument::verify(QtBytes::view(manifestBytes), QtBytes::view(*sb), QtBytes::view(m_config.publicKey)));
                if (!bad.isEmpty()) { failJob(QStringLiteral("verify"), QStringLiteral("manifest signature: %1").arg(bad)); return; }
                std::string perr;
                const auto m = Manifest::fromJson(QtBytes::view(manifestBytes), &perr);
                if (!m) { failJob(QStringLiteral("verify"), QStringLiteral("manifest invalid: %1").arg(q(perr))); return; }
                // The tag chooses the release, the signed manifest decides what it is: they must agree.
                if (q(m->product) != j.spec.product || Version(m->version) != j.target) {
                    failJob(QStringLiteral("verify"), QStringLiteral("manifest describes %1 %2, expected %3 %4").arg(q(m->product), q(m->version.toString()), j.spec.product, j.spec.version));
                    return;
                }
                if (m->minAgent && Version(*m->minAgent) > kAgentVersion) { failJob(QStringLiteral("verify"), QStringLiteral("requires agent %1 or newer").arg(q(m->minAgent->toString()))); return; }
                const Artifact *art = m->artifactFor(m_config.platform.toStdString());
                if (!art) { failJob(QStringLiteral("verify"), QStringLiteral("no artifact for %1").arg(m_config.platform)); return; }
                if (!j.from.isEmpty()) {
                    const auto cur = Version::parse(j.from);
                    if (cur && *cur < j.target && !m->upgradeFrom.contains(cur->std())) { failJob(QStringLiteral("verify"), QStringLiteral("%1 cannot be installed over %2 (upgrade_from %3)").arg(j.spec.version, j.from, q(m->upgradeFrom.toString()))); return; }
                    // A manual downgrade needs the target release's consent. Downgrades the signed policy decided
                    // (recall -> previous, pins) and the automatic rollback after a failed health check do not.
                    // One exception: undoing a recent update, i.e. going back to the version installed just before
                    // (see undoRefusal for the exact conditions).
                    if (cur && j.target < *cur && !m->downgradeAllowed && !j.spec.automatic) {
                        const QString notUndo = undoRefusal(j.spec.product, j.from, j.target);
                        if (!notUndo.isEmpty()) {
                            failJob(QStringLiteral("verify"), QStringLiteral("%1 does not allow manual downgrades (its release was not published with --allow-downgrade), and this is not an undo of a recent update: %2. To go back to it anyway, pin it in the policy (updraftctl policy pin)").arg(j.spec.version, notUndo));
                            return;
                        }
                        log(QStringLiteral("info"), j.spec.product, QStringLiteral("going back from %1 to %2: allowed as an undo of a recent update").arg(j.from, j.spec.version));
                    }
                }
                if (art->external()) {
                    const QString refusal = externalRefusal(*art, j.spec.product);
                    if (!refusal.isEmpty()) { failJob(QStringLiteral("verify"), refusal); return; }
                }
                if (art->url.empty() && !j.release.asset(q(art->asset))) { failJob(QStringLiteral("resolve"), QStringLiteral("release is missing asset %1").arg(q(art->asset))); return; }
                j.manifest = *m;
                j.artifact = *art;
                phaseDownload(j);
            });
        });
    });
}

void AgentEngine::phaseDownload(Job &j)
{
    j.phase = QStringLiteral("download");
    j.pkgPath = cachePath(j.spec.product, j.spec.version);
    qint64 size = 0;
    if (QFileInfo::exists(j.pkgPath) && sha256OfFile(j.pkgPath, &size) == q(j.artifact.sha256).toLower() && size == j.artifact.size) {
        progress(j, QStringLiteral("download"), 1, QStringLiteral("Using cached package"));
        phasePreflight(j);
        return;
    }
    QFile::remove(j.pkgPath);   // stale or corrupt cache entry
    // Delta shortcut: when the manifest lists a delta from the version that is installed, the package for that version
    // is still in the cache, and the delta is smaller than the full package, fetch only the difference.
    if (!j.from.isEmpty() && j.spec.kind != u"rollback") {
        const auto fromV = Version::parse(j.from);
        const DeltaRef *d = fromV ? j.artifact.deltaFrom(fromV->std()) : nullptr;
        const ReleaseAsset *asset = d ? j.release.asset(q(d->asset)) : nullptr;
        if (d && asset && d->size < j.artifact.size && QFileInfo::exists(cachePath(j.spec.product, j.from))) {
            j.deltaPath = j.pkgPath + QStringLiteral(".udelta");
            DownloadRequest dr;
            dr.request = m_source->downloadRequest(*asset);
            dr.destPath = j.deltaPath;
            dr.expectedSize = d->size;
            dr.expectedSha256 = q(d->sha256).toLower();
            progress(j, QStringLiteral("download"), 0, QStringLiteral("Downloading update (%1 instead of %2)").arg(q(d->asset), q(j.artifact.asset)),
                     {{"delta", true}, {"deltaBytes", double(d->size)}, {"fullBytes", double(j.artifact.size)}});
            j.downloadId = m_downloads.enqueue(dr);
            return;
        }
    }
    downloadFull(j);
}

// The delta arrived (size and hash already verified by the download manager): rebuild the package from the cached
// base. The *full* package hash from the signed manifest is checked again; anything wrong falls back to a full download.
void AgentEngine::finishDelta(Job &j)
{
    progress(j, QStringLiteral("download"), 1, QStringLiteral("Rebuilding the package from the delta"));
    const QString base = cachePath(j.spec.product, j.from);
    const auto r = pkg::Delta::apply(QString(base).toStdString(), QString(j.deltaPath).toStdString(), QString(j.pkgPath).toStdString());
    QFile::remove(j.deltaPath);
    j.deltaPath.clear();
    qint64 size = 0;
    if (r && sha256OfFile(j.pkgPath, &size) == q(j.artifact.sha256).toLower() && size == j.artifact.size) {
        log(QStringLiteral("info"), j.spec.product, QStringLiteral("package rebuilt from a delta"));
        phasePreflight(j);
        return;
    }
    log(QStringLiteral("warn"), j.spec.product, QStringLiteral("delta could not be used (%1); downloading the full package").arg(r ? QStringLiteral("hash mismatch") : QString::fromStdString(r.error().message)));
    QFile::remove(j.pkgPath);
    downloadFull(j);
}

void AgentEngine::downloadFull(Job &j)
{
    DownloadRequest dr;
    if (j.artifact.url.empty()) {
        dr.request = m_source->downloadRequest(*j.release.asset(q(j.artifact.asset)));
    } else {   // pinned to the vendor: a plain request, never the update source's credentials, and no hop off the allowed hosts
        dr.request = QNetworkRequest(QUrl(q(j.artifact.url)));
        dr.request.setRawHeader("User-Agent", "updraft-agent");
        dr.request.setTransferTimeout(30000);
        dr.allowedHosts = m_config.externalInstallers.hosts;
    }
    dr.destPath = j.pkgPath;
    dr.expectedSize = j.artifact.size;
    dr.expectedSha256 = q(j.artifact.sha256).toLower();
    progress(j, QStringLiteral("download"), 0, QStringLiteral("Downloading %1").arg(j.artifact.url.empty() ? q(j.artifact.asset) : QUrl(q(j.artifact.url)).fileName()));
    j.downloadId = m_downloads.enqueue(dr);
}

void AgentEngine::phasePreflight(Job &j)
{
    j.phase = QStringLiteral("preflight");
    progress(j, QStringLiteral("preflight"), 0, QStringLiteral("Checking disk space"));
    const QStorageInfo si(m_config.stateDir);
    const qint64 needed = j.artifact.size * (j.artifact.external() ? 2 : 3);   // a vendor installer is run in place, not unpacked
    if (si.isValid() && si.bytesAvailable() < needed) {
        failJob(QStringLiteral("preflight"), QStringLiteral("not enough disk space (%1 MiB free, %2 MiB needed)").arg(si.bytesAvailable() >> 20).arg(needed >> 20));
        return;
    }
    if (j.spec.automatic && !j.spec.approved && j.spec.kind != u"rollback" && !productConfig(j.spec.product)->self) {
        QString reason;
        QDateTime until;
        if (!j.spec.prestage.isEmpty()) {
            reason = j.spec.prestage;   // fetched ahead of time: it is not this machine's target yet
        } else {
            QJsonObject p = pending(j.spec.product);
            if (p.value(u"version").toString() != j.spec.version) p = {};
            const Gate g = installGate(j.spec.product, p);
            reason = g.reason;
            until = g.until;
        }
        if (!reason.isEmpty()) { holdReady(j, reason, until); return; }
    }
    phaseInstall(j);
}

void AgentEngine::phaseInstall(Job &j)
{
    j.phase = QStringLiteral("install");
    progress(j, QStringLiteral("install"), 0, QStringLiteral("Installing %1 %2").arg(j.spec.product, j.spec.version));
    const ProductConfig *pc = productConfig(j.spec.product);
    QString mode = QStringLiteral("install");
    if (!j.from.isEmpty()) {
        const auto cur = Version::parse(j.from);
        mode = cur && j.target < *cur ? QStringLiteral("downgrade") : (cur && *cur == j.target ? QStringLiteral("repair") : QStringLiteral("upgrade"));
    }
    if (j.artifact.external()) { phaseExternal(j); return; }
    if (pc->self) { handOffSelfUpdate(j, mode); return; }
    const int id = j.id;
    const QString pkg = j.pkgPath, from = j.from, instDir = pc->installDir, dbFile = dbPath(), stateDir = m_config.stateDir;
    const QString sha = q(j.artifact.sha256);   // from the signed manifest: setup re-checks it on its private copy
    const AgentConfig cfg = m_config;
    std::atomic<bool> *cancelFlag = &j.cancel;
    j.thread = QThread::create([this, id, pkg, sha, from, instDir, dbFile, stateDir, cfg, mode, cancelFlag] {
        uds::RunResult r;
        StateDb wdb;   // a database connection is not thread-safe: the worker has its own
        if (!wdb.open(dbFile)) {
            r.error = QStringLiteral("cannot open the state database: %1").arg(wdb.lastError());
        } else {
            uds::StateJournalSink sink(&wdb, id);
            setup::SetupOptions so;
            so.package = pkg;
            so.trustedSha256 = sha;   // from the signed manifest: stands in for a package signature
            so.instDir = instDir;
            so.silent = true;
            so.systemOverride = cfg.system;
            so.allowForeignTarget = cfg.allowForeignTarget;
            setup::SetupSession session(so);
            // preparing the package (copy, hash, unpack) is the first 30% of the install phase, the script the rest
            session.setLoadProgress([this, id](double f, const QString &stage) {
                QMetaObject::invokeMethod(this, [this, id, f, stage] {
                    if (m_job && m_job->id == id) progress(*m_job, QStringLiteral("install"), kPrepareShare * f, stage, {{"stage", stage}});
                }, Qt::QueuedConnection);
            });
            QString err;
            if (!session.load(&err)) {
                r.error = err;
            } else {
                session.setJournal(&sink, uds::Journal::backupDirFor(stateDir, id));
                session.setMode(mode, from);
                WorkerHost host;
                host.cancelFlag = cancelFlag;
                host.onProgress = [this, id](int i, int n, const QString &d) {
                    QMetaObject::invokeMethod(this, [this, id, i, n, d] {
                        if (!m_job || m_job->id != id) return;
                        m_job->ops.op(i, n, d);
                        progress(*m_job, QStringLiteral("install"), kPrepareShare + (1 - kPrepareShare) * m_job->ops.fraction(), d, {{"opIndex", i}, {"opCount", n}});
                    }, Qt::QueuedConnection);
                };
                host.onStep = [this, id](qint64 done, qint64 total, const QString &item) {
                    QMetaObject::invokeMethod(this, [this, id, done, total, item] {
                        if (!m_job || m_job->id != id) return;
                        Job &j = *m_job;
                        j.ops.step(done, total, item);
                        progress(j, QStringLiteral("install"), kPrepareShare + (1 - kPrepareShare) * j.ops.fraction(), j.ops.detail(),
                                 {{"opIndex", j.ops.index()}, {"opCount", j.ops.count()}, {"item", item}, {"bytes", double(done)}, {"total", double(total)}});
                    }, Qt::QueuedConnection);
                };
                host.onDetail = [this, id](const QString &l) {
                    QMetaObject::invokeMethod(this, [this, id, l] { if (m_job && m_job->id == id) emit event(QStringLiteral("jobLog"), {{"job", id}, {"line", l}}); }, Qt::QueuedConnection);
                };
                r = session.install(&host);
            }
        }
        QMetaObject::invokeMethod(this, [this, id, r] { onInstallDone(id, r); }, Qt::QueuedConnection);
    });
    j.thread->start();
}

// What was installed by a vendor installer, kept so a rollback knows how to remove it.
QJsonObject AgentEngine::vendorRecord(const QString &product) const
{
    return QJsonDocument::fromJson(m_db.setting(QStringLiteral("external.") + product).toByteArray()).object();
}

// Empty when `product` can be rolled back: it was not installed by a vendor installer, or its manifest says how to remove it.
QString AgentEngine::vendorRollbackRefusal(const QString &product) const
{
    const QJsonObject rec = vendorRecord(product);
    if (rec.isEmpty()) return {};
    const auto spec = InstallerSpec::fromJson(QtJson::fromQt(rec.value(u"installer")));
    if (!spec || !spec->uninstall) return QStringLiteral("%1 %2 was installed by a vendor installer whose manifest gives no way to uninstall it, so Updraft cannot roll it back; remove it by hand and install the older version").arg(product, rec.value(u"version").toString());
    if (spec->attended) return QStringLiteral("attended installers are removed by hand");
    return {};
}

// Why this machine may not run a vendor installer for `product` ("" = it may). The machine's own config decides: a signed
// manifest alone never makes the agent run a vendor's code.
QString AgentEngine::externalRefusal(const Artifact &art, const QString &product) const
{
    const auto &ext = m_config.externalInstallers;
    if (!ext.enabled) return QStringLiteral("%1 is a vendor installer, and vendor installers are off on this machine (config: external_installers.enabled)").arg(product);
    if (!ext.products.contains(product)) return QStringLiteral("%1 may not use a vendor installer on this machine (add it to external_installers.products)").arg(product);
    if (productConfig(product)->self) return QStringLiteral("the updater cannot update itself with a vendor installer");
    if (art.installer->license && !ext.licenses.contains(q(art.installer->license->name)) && !m_acceptedLicenses.value(product).contains(q(art.installer->license->name)))
        return QStringLiteral("%1 needs the licence \"%2\" (%3), which is not in external_installers.licenses").arg(product, q(art.installer->license->name), q(art.installer->license->textUrl));
    if (art.url.empty()) return {};
    const QString host = QUrl(q(art.url)).host().toLower();
    if (!ext.hosts.contains(host)) return QStringLiteral("%1 downloads from %2, which is not in external_installers.hosts").arg(product, host);
    return {};
}

// Runs the vendor's installer from the verified cache copy on a worker thread. It cannot be rolled back from here, so a
// failure is reported as a failure; the success path is shared with packages (record the version, health check, report).
void AgentEngine::phaseExternal(Job &j)
{
    if (j.artifact.installer->attended) { holdReady(j, QStringLiteral("attended"), {}); return; }
    j.phase = QStringLiteral("install");
    progress(j, QStringLiteral("install"), 0, QStringLiteral("Running the %1 installer").arg(q(InstallerSpec::typeName(j.artifact.installer->type))));
    const int id = j.id;
    const InstallerSpec spec = *j.artifact.installer;
    const QString file = j.pkgPath, sha = q(j.artifact.sha256), os = m_config.platform.section(u'-', 0, 0);
    const qint64 size = j.artifact.size;
    std::atomic<bool> *cancelFlag = &j.cancel;
    const QJsonObject old = j.spec.kind == u"rollback" ? vendorRecord(j.spec.product) : QJsonObject();   // what to remove before going back
    j.thread = QThread::create([this, id, spec, file, sha, size, os, cancelFlag, old] {
        ExternalInstaller::Host host;
        host.cancel = cancelFlag;
        host.line = [this, id](const QString &l) {
            QMetaObject::invokeMethod(this, [this, id, l] { if (m_job && m_job->id == id) emit event(QStringLiteral("jobLog"), {{"job", id}, {"line", l}}); }, Qt::QueuedConnection);
        };
        ExternalResult er;
        if (!old.isEmpty()) er = removeVendorInstall(old, os, host);
        const bool removed = er.ok;
        if (old.isEmpty() || er.ok) er = ExternalInstaller::run(spec, file, sha, size, os, host);
        er.uninstalled = removed;
        uds::RunResult r;
        r.ok = er.ok;
        r.error = er.error;
        // multi-gigabyte installers do not stay in the cache once they have done their job, unless the uninstaller needs the file
        if (er.ok && !ExternalInstaller::uninstallUsesFile(spec)) QFile::remove(file);
        QMetaObject::invokeMethod(this, [this, id, r, er] {
            if (er.uninstalled) forgetVendorInstall(m_job ? m_job->spec.product : QString());
            if (er.rebootRequired && m_job && m_job->id == id) log(QStringLiteral("warn"), m_job->spec.product, QStringLiteral("the installer asks for a restart (exit code %1)").arg(er.exitCode));
            onInstallDone(id, r);
        }, Qt::QueuedConnection);
    });
    j.thread->start();
}

// Runs the uninstall recorded when `old` was installed (the signed manifest of that release, checked again by the parser).
ExternalResult AgentEngine::removeVendorInstall(const QJsonObject &old, const QString &os, const ExternalInstaller::Host &host)
{
    ExternalResult res;
    std::string why;
    const auto spec = InstallerSpec::fromJson(QtJson::fromQt(old.value(u"installer")), &why);
    if (!spec) { res.error = QStringLiteral("the recorded installer description is invalid: %1").arg(q(why)); return res; }
    res = ExternalInstaller::uninstall(*spec, old.value(u"file").toString(), old.value(u"sha256").toString(), qint64(old.value(u"size").toDouble()), os, host);
    if (!res.ok) res.error = QStringLiteral("could not uninstall %1: %2").arg(old.value(u"version").toString(), res.error);
    else if (const QString f = old.value(u"file").toString(); !f.isEmpty()) QFile::remove(f);
    return res;
}

// The vendor install is gone: nothing is installed until the older one succeeds.
void AgentEngine::forgetVendorInstall(const QString &product)
{
    if (product.isEmpty()) return;
    m_db.setSetting(QStringLiteral("external.") + product, QString());
    m_db.setSetting(QStringLiteral("delivery.") + product, QString());
    ProductRecord rec = m_db.product(product).value_or(ProductRecord{});
    rec.name = product;
    rec.installedVersion.clear();
    m_db.upsertProduct(rec);
    log(QStringLiteral("info"), product, QStringLiteral("the installed version was removed by its uninstaller"));
}

void AgentEngine::onInstallDone(int jobId, const uds::RunResult &r)
{
    if (!m_job || m_job->id != jobId) return;
    Job &j = *m_job;
    if (j.thread) { j.thread->wait(); delete j.thread; j.thread = nullptr; }
    if (!r.ok) {
        const QString state = r.rolledBack || r.cancelled ? QStringLiteral("rolledback") : QStringLiteral("failed");
        finishJob(false, state, r.cancelled ? QStringLiteral("cancelled") : r.error + (r.rolledBack ? QStringLiteral(" (changes rolled back)") : QString()));
        return;
    }
    const QList<InstallLogEntry> oldLog = j.from.isEmpty() ? QList<InstallLogEntry>() : m_db.installLog(j.spec.product, j.from);
    m_db.replaceInstallLog(j.spec.product, j.spec.version, r.installLog);
    if (!j.from.isEmpty() && j.from != j.spec.version && !j.artifact.external()) {   // a vendor installer keeps no log of its files here
        cleanupStaleFiles(j.spec.product, oldLog, r.installLog);
        m_db.clearInstallLog(j.spec.product, j.from);
    }
    ProductRecord rec = m_db.product(j.spec.product).value_or(ProductRecord{});
    rec.name = j.spec.product;
    rec.previousVersion = j.from != j.spec.version ? j.from : rec.previousVersion;
    rec.installedVersion = j.spec.version;
    rec.state = QStringLiteral("idle");
    m_db.upsertProduct(rec);
    // Whether this version may later be undone without consent comes from its own signed manifest; unknown = no.
    const bool undo = q(j.manifest.product) == j.spec.product && Version(j.manifest.version) == j.target && j.manifest.undoAllowed && (!j.artifact.external() || j.artifact.installer->uninstall);   // a vendor install can be undone only if its manifest says how to remove it
    m_db.setSetting(QStringLiteral("undo.allowed.") + j.spec.product, undo ? QStringLiteral("1") : QStringLiteral("0"));
    m_db.setSetting(QStringLiteral("delivery.") + j.spec.product, j.artifact.external() ? QStringLiteral("vendor") : QString());
    m_db.setSetting(QStringLiteral("external.") + j.spec.product, j.artifact.external()
        ? QString::fromUtf8(QJsonDocument(QJsonObject{{"version", j.spec.version}, {"installer", QtJson::toQt(j.artifact.installer->toJson())}, {"sha256", q(j.artifact.sha256)}, {"size", double(j.artifact.size)}, {"file", j.pkgPath}}).toJson(QJsonDocument::Compact))
        : QString());
    for (const QString &w : r.warnings) log(QStringLiteral("warn"), j.spec.product, w);
    phaseHealthCheck(j);
}

void AgentEngine::cleanupStaleFiles(const QString &product, const QList<InstallLogEntry> &oldLog, const QList<InstallLogEntry> &newLog)
{
    QSet<QString> keep;
    for (const InstallLogEntry &e : newLog) keep.insert(e.kind + u'\0' + e.target);
    QStringList dirs;
    int removed = 0;
    for (const InstallLogEntry &e : oldLog) {
        if (keep.contains(e.kind + u'\0' + e.target)) continue;
        if (e.kind == u"file" || e.kind == u"symlink" || e.kind == u"pending_delete") { if (QFile::remove(e.target)) ++removed; }
        else if (e.kind == u"dir") dirs << e.target;
    }
    std::sort(dirs.begin(), dirs.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    for (const QString &d : dirs) QDir().rmdir(d);   // only succeeds when empty
    if (removed) log(QStringLiteral("info"), product, QStringLiteral("removed %1 file(s) the new version no longer ships").arg(removed));
}

void AgentEngine::phaseHealthCheck(Job &j)
{
    const ProductConfig *pc = productConfig(j.spec.product);
    // Rollbacks are the escape hatch: they are never health-gated (that could flap between two versions).
    if (pc->healthCheck.isEmpty() || j.spec.kind == u"rollback") { finishJob(true, QStringLiteral("succeeded"), {}); return; }
    j.phase = QStringLiteral("health");
    progress(j, QStringLiteral("health"), 0, QStringLiteral("Running health check"));
    const int id = j.id;
    j.health = new QProcess(this);
    auto *timer = new QTimer(j.health);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, j.health, [p = j.health] { p->kill(); });
    connect(j.health, &QProcess::finished, this, [this, id](int code, QProcess::ExitStatus st) {
        if (!m_job || m_job->id != id) return;
        Job &jj = *m_job;
        jj.health->deleteLater();
        jj.health = nullptr;
        if (st == QProcess::NormalExit && code == 0) { finishJob(true, QStringLiteral("succeeded"), {}); return; }
        const QString from = jj.from, product = jj.spec.product;
        finishJob(false, QStringLiteral("failed"), QStringLiteral("health check failed (exit %1)").arg(code));
        // Automatic rollback to the previous version, from the package cache when possible.
        if (!from.isEmpty()) {
            log(QStringLiteral("warn"), product, QStringLiteral("rolling back to %1 after a failed health check").arg(from));
            QString err;
            m_failedTarget.remove(product);
            enqueue({product, from, QStringLiteral("rollback"), true}, &err);
        }
    });
    connect(j.health, &QProcess::errorOccurred, this, [this, id](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && m_job && m_job->id == id && m_job->health) m_job->health->kill();
    });
    j.health->start(pc->healthCheck.first(), pc->healthCheck.mid(1));
    timer->start(pc->healthCheckTimeoutMs);
}

void AgentEngine::finishJob(bool ok, const QString &state, const QString &error)
{
    if (!m_job) return;
    Job &j = *m_job;
    m_db.updateJob(j.id, state, ok ? QStringLiteral("done") : j.phase, ok ? 1.0 : 0.0, error);
    if (ok) {
        // what was waiting for approval is settled once that version (or a newer one) is installed
        const QJsonObject p = pending(j.spec.product);
        const auto waiting = Version::parse(p.value(u"version").toString());
        if (!p.isEmpty() && (!waiting || !(j.target < *waiting))) setPending(j.spec.product, {});
        m_db.clearJournal(j.id);
        QDir(uds::Journal::backupDirFor(m_config.stateDir, j.id)).removeRecursively();
        pruneCache(j.spec.product);
    } else {
        ProductRecord rec = m_db.product(j.spec.product).value_or(ProductRecord{});
        rec.name = j.spec.product;
        rec.state = QStringLiteral("idle");
        m_db.upsertProduct(rec);
        if (j.spec.automatic) m_failedTarget.insert(j.spec.product, j.spec.version);
    }
    const double seconds = j.clock.elapsedMs() / 1000.0;
    queueReport(j, state, error);
    log(ok ? QStringLiteral("info") : QStringLiteral("error"), j.spec.product,
        ok ? QStringLiteral("%1 to %2 succeeded in %3").arg(j.spec.kind, j.spec.version, formatDuration(seconds))
           : QStringLiteral("%1 to %2 %3 after %4: %5").arg(j.spec.kind, j.spec.version, state, formatDuration(seconds), error));
    emit event(QStringLiteral("jobFinished"), {{"job", j.id}, {"product", j.spec.product}, {"kind", j.spec.kind}, {"version", j.spec.version}, {"ok", ok}, {"state", state}, {"error", error}, {"seconds", seconds}});
    if (j.thread) { j.thread->wait(); delete j.thread; j.thread = nullptr; }
    const bool again = ok && j.spec.automatic && j.spec.kind != u"rollback" && j.spec.prestage.isEmpty();
    m_job.reset();
    emit event(QStringLiteral("stateChanged"), status());
    // A successful install may free this machine to fetch what was announced for later (the next version, the target
    // it was outside the rollout for). Only an automatic install looks again: a manual one or a rollback is the user's
    // or the health check's decision, and failures never loop.
    if (again && m_queue.isEmpty()) reevaluate();
    maybeQueueState();
    pump();
    if (!busy()) emit idle();
}

void AgentEngine::failJob(const QString &phase, const QString &error)
{
    if (!m_job) return;
    finishJob(false, QStringLiteral("failed"), QStringLiteral("%1: %2").arg(phase, error));
}

// ---------------------------------------------------------------- fleet reports

// One record per finished job. Only what a fleet view needs: no user names, paths, host names or IP addresses, and
// no error text (it can contain paths), only the phase that failed. The machine is a hash of the publisher key and the
// machine id, so two publishers cannot match up their machines.
void AgentEngine::queueReport(const Job &j, const QString &outcome, const QString &error)
{
    if (m_config.report.url.isEmpty()) return;
    QString code;
    if (!error.isEmpty()) {
        static const QStringList kPhases = {"resolve", "verify", "download", "preflight"};
        const QString head = error.section(u':', 0, 0);
        code = kPhases.contains(head) ? head
             : error.startsWith(u"health check") ? QStringLiteral("health")
             : error == u"cancelled" ? QStringLiteral("cancelled")
             : QStringLiteral("install");
    }
    const auto rec = m_db.product(j.spec.product);
    const ProductConfig *pc = productConfig(j.spec.product);
    const QByteArray machine = QCryptographicHash::hash(m_config.publicKey + '|' + m_config.machineId.toUtf8(), QCryptographicHash::Sha256).toHex().left(32);
    QJsonObject r{{"machine", QString::fromLatin1(machine)}, {"platform", m_config.platform}, {"agent", kAgentVersion.toString()},
                  {"product", j.spec.product}, {"from", j.from}, {"version", j.spec.version},
                  {"channel", rec && !rec->channel.isEmpty() ? rec->channel : (pc ? pc->channel : QString())},
                  {"kind", j.spec.kind}, {"automatic", j.spec.automatic}, {"outcome", outcome}, {"rollback", j.spec.kind == u"rollback" || outcome == u"rolledback"},
                  {"ts", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
    if (!code.isEmpty()) r["error_code"] = code;
    m_db.queueReport(QJsonDocument(r).toJson(QJsonDocument::Compact), 100);
    QMetaObject::invokeMethod(this, &AgentEngine::flushReports, Qt::QueuedConnection);
}

// A snapshot of this machine, not an event: per product what is installed and what is downloaded and waiting (and until
// when). It is only sent when it differs from the last one, or after a day. Same privacy rules as job reports; the host
// groups are the admin's own labels for rings and are what lets a fleet view roll machines up.
QString AgentEngine::machineHash() const
{
    return QString::fromLatin1(QCryptographicHash::hash(m_config.publicKey + '|' + m_config.machineId.toUtf8(), QCryptographicHash::Sha256).toHex().left(32));
}

void AgentEngine::maybeQueueTelemetry()
{
    if (m_config.report.url.isEmpty() || !m_config.report.telemetry) return;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QDateTime last = QDateTime::fromString(m_db.setting(QStringLiteral("telemetry.report.ts")).toString(), Qt::ISODate);
    const int everyMinutes = std::min(60, std::max(1, m_config.checkIntervalMinutes));
    if (last.isValid() && last.secsTo(now) < everyMinutes * 60) return;
    TelemetryCollector::Inputs in;
    in.uptimeSeconds = m_startedAt.secsTo(now);
    in.queuedReports = m_db.pendingReportCount();
    in.machineHash = machineHash();
    in.agentVersion = kAgentVersion.toString();
    QJsonObject r = TelemetryCollector::collect(m_config, in);
    r["ts"] = now.toString(Qt::ISODate);
    m_db.setSetting(QStringLiteral("telemetry.report.ts"), now.toString(Qt::ISODate));
    m_db.queueReport(QJsonDocument(r).toJson(QJsonDocument::Compact), 100);
    QMetaObject::invokeMethod(this, &AgentEngine::flushReports, Qt::QueuedConnection);
}

void AgentEngine::maybeQueueState()
{
    maybeQueueTelemetry();
    if (m_config.report.url.isEmpty() || !m_config.report.state) return;
    QJsonArray products;
    for (const ProductConfig &pc : m_config.products) {
        const auto rec = m_db.product(pc.name);
        QJsonObject o{{"product", pc.name}, {"installed", rec ? rec->installedVersion : QString()},
                      {"channel", rec && !rec->channel.isEmpty() ? rec->channel : pc.channel}, {"install_mode", installModeFor(pc.name)}};
        if (m_db.setting(QStringLiteral("delivery.") + pc.name).toString() == u"vendor") o["delivery"] = QStringLiteral("vendor");   // installed by the vendor's own installer
        if (const QJsonObject p = pending(pc.name); !p.isEmpty()) {
            o["ready"] = p.value(u"version").toString();
            o["ready_reason"] = p.value(u"reason").toString(QStringLiteral("approval"));
            if (p.contains(u"installAt")) o["install_at"] = p.value(u"installAt").toString();
        }
        products.append(o);
    }
    QJsonArray groups;
    for (const QString &g : m_config.hostGroups) groups.append(g);
    const QByteArray machine = QCryptographicHash::hash(m_config.publicKey + '|' + m_config.machineId.toUtf8(), QCryptographicHash::Sha256).toHex().left(32);
    QJsonObject r{{"type", "state"}, {"machine", QString::fromLatin1(machine)}, {"platform", m_config.platform}, {"agent", kAgentVersion.toString()}, {"products", products}};
    if (!groups.isEmpty()) r["host_groups"] = groups;
    const QByteArray sig = QCryptographicHash::hash(QJsonDocument(r).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex();
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QDateTime last = QDateTime::fromString(m_db.setting(QStringLiteral("state.report.ts")).toString(), Qt::ISODate);
    if (sig == m_db.setting(QStringLiteral("state.report.sig")).toByteArray() && last.isValid() && last.secsTo(now) < 24 * 3600) return;
    r["ts"] = now.toString(Qt::ISODate);
    m_db.setSetting(QStringLiteral("state.report.sig"), QString::fromLatin1(sig));
    m_db.setSetting(QStringLiteral("state.report.ts"), now.toString(Qt::ISODate));
    m_db.queueReport(QJsonDocument(r).toJson(QJsonDocument::Compact), 100);
    QMetaObject::invokeMethod(this, &AgentEngine::flushReports, Qt::QueuedConnection);
}

void AgentEngine::queueCommandResult(const QString &commandId, const QString &outcome, const QString &code)
{
    QJsonObject r{{"type", "command_result"}, {"machine", machineHash()}, {"command", commandId}, {"outcome", outcome}, {"code", code}};
    m_db.queueReport(QJsonDocument(r).toJson(QJsonDocument::Compact), 100);
}

void AgentEngine::handleCommands(const QJsonArray &envelopes)
{
    for (const QJsonValue &e : envelopes) {
        const QByteArray bytes = QJsonDocument(e.toObject()).toJson(QJsonDocument::Compact);
        const fleet::CommandContext ctx{machineHash().toStdString(), QtText::toStd(m_config.hostGroups), base::Time::now(),
                                        m_db.setting(QStringLiteral("command.serial")).toLongLong()};
        const auto v = fleet::CommandVerifier::verify(QtBytes::view(bytes), QtBytes::view(m_config.publicKey), ctx);
        if (v.notForThisMachine) continue;
        if (!v.command) { log(QStringLiteral("warn"), {}, QStringLiteral("ignored a command: %1").arg(QString::fromStdString(v.error))); continue; }
        // The serial is recorded before the command runs, so a crash in the middle can never replay it.
        m_db.setSetting(QStringLiteral("command.serial"), QString::number(v.command->serial));
        const auto result = CommandExecutor(*this).run(*v.command);
        const QString id = QString::fromStdString(v.command->id);
        log(QStringLiteral("info"), QString::fromStdString(v.command->product),
            QStringLiteral("command %1 (%2): %3").arg(id, QString::fromStdString(fleet::CommandCodec::actionName(v.command->action)), result.outcome));
        queueCommandResult(id, result.outcome, result.code);
        QMetaObject::invokeMethod(this, &AgentEngine::flushReports, Qt::QueuedConnection);
    }
}

void AgentEngine::flushReports()
{
    if (m_config.report.url.isEmpty() || m_reportInFlight) return;
    const auto batch = m_db.pendingReports(20);
    if (batch.isEmpty() && !m_config.report.commands) return;
    QJsonArray reports;
    QList<qint64> ids;
    for (const auto &[id, body] : batch) { ids << id; reports.append(QJsonDocument::fromJson(body).object()); }
    io::HttpRequest req;
    req.method = "POST";
    req.url = m_config.report.url.toEncoded().toStdString();
    req.setHeader("Content-Type", "application/json");
    req.setHeader("User-Agent", m_config.github.userAgent.toStdString());
    if (!m_config.report.token.isEmpty()) req.setHeader("Authorization", "Bearer " + m_config.report.token.toStdString());
    req.timeoutMs = 30000;   // the backend never follows redirects: the token goes to this URL only
    m_reportInFlight = true;
    QJsonObject body{{"reports", reports}};
    if (m_config.report.commands) {
        body["machine"] = machineHash();
        body["host_groups"] = QJsonArray::fromStringList(m_config.hostGroups);
        body["after"] = double(m_db.setting(QStringLiteral("command.serial")).toLongLong());
    }
    req.body = QJsonDocument(body).toJson(QJsonDocument::Compact).toStdString();
    // A 2xx status means the server took the reports, even if the answer is then cut short: keep that rule, or the
    // same reports would be sent twice.
    auto reply = std::make_shared<std::pair<int, QByteArray>>(0, QByteArray());
    io::HttpClient::Handlers h;
    h.onResponse = [reply](const io::HttpResponse &r) { reply->first = r.status; return true; };
    h.onData = [reply](std::string_view chunk) { reply->second.append(chunk.data(), qsizetype(chunk.size())); return true; };
    h.onDone = [this, reply, ids](const base::Error *) { onReportReply(reply->first, reply->second, ids); };
    m_http->send(std::move(req), std::move(h));
}

void AgentEngine::onReportReply(int status, const QByteArray &answer, const QList<qint64> &ids)
{
    m_reportInFlight = false;
    if (status >= 200 && status < 300) {
        m_db.dropReports(ids);
        if (m_config.report.commands) handleCommands(QJsonDocument::fromJson(answer).object().value(u"commands").toArray());
        if (m_db.pendingReportCount() > 0) flushReports();
    } else if (status == 400 || status == 413) {
        m_db.dropReports(ids);   // the server will never take these: don't send them forever
        log(QStringLiteral("warn"), {}, QStringLiteral("report server refused %1 report(s) (HTTP %2)").arg(ids.size()).arg(status));
    }
    // otherwise (offline, 401, 5xx): keep them for the next check
}

// ---------------------------------------------------------------- ask before installing

QString AgentEngine::installModeFor(const QString &product) const
{
    const ProductConfig *pc = productConfig(product);
    return pc && !pc->installMode.isEmpty() ? pc->installMode : m_config.installMode;
}

QJsonObject AgentEngine::pending(const QString &product) const
{
    return QJsonDocument::fromJson(m_db.setting(QStringLiteral("pending.") + product).toByteArray()).object();
}

void AgentEngine::setPending(const QString &product, const QJsonObject &p)
{
    m_db.setSetting(QStringLiteral("pending.") + product, p.isEmpty() ? QByteArray() : QJsonDocument(p).toJson(QJsonDocument::Compact));
}

// The package is downloaded and verified: keep it, remember the release (with its notes) and wait (for the user, a
// maintenance window, a scheduled time, or the rollout reaching this machine).
void AgentEngine::holdReady(Job &j, const QString &reason, const QDateTime &until)
{
    const QJsonObject old = pending(j.spec.product);
    const bool same = old.value(u"version").toString() == j.spec.version;
    const QString oldReason = old.value(u"reason").toString();
    const bool ahead = reason == u"rollout" || reason == u"next";
    const bool oldAhead = oldReason == u"rollout" || oldReason == u"next";
    // a package fetched ahead of time never replaces the release that is waiting for this machine's own target
    const bool keepOld = ahead && !old.isEmpty() && !same && !oldAhead;
    QString since = same && old.contains(u"since") ? old.value(u"since").toString() : m_now().toString(Qt::ISODate);
    if (same && oldAhead && !ahead) since = m_now().toString(Qt::ISODate);
    const QString mode = installModeFor(j.spec.product);
    const bool approval = reason == u"approval";
    const QString state = approval ? QStringLiteral("awaiting-approval") : QStringLiteral("ready");
    QJsonObject p{{"version", j.spec.version}, {"from", j.from}, {"since", since}, {"mode", mode}, {"reason", reason},
                  {"notes", q(j.manifest.notesMarkdown).left(64 * 1024)}};
    if (j.manifest.released) p["released"] = q(base::Time::toIso(*j.manifest.released, false));
    if (reason == u"attended")
        p["external"] = QJsonObject{{"installer", QtJson::toQt(j.artifact.installer->toJson())}, {"sha256", q(j.artifact.sha256)}, {"size", double(j.artifact.size)}, {"url", q(j.artifact.url)}};
    if (until.isValid()) p["installAt"] = until.toString(Qt::ISODate);
    if (same) for (const char *k : {"approved", "when"}) if (old.contains(QLatin1String(k))) p[QLatin1String(k)] = old.value(QLatin1String(k));
    if (j.spec.forceAfterHours >= 0 && !ahead) {
        QDateTime base = QDateTime::fromString(since, Qt::ISODate);
        if (const auto &fl = m_targetInfo.value(j.spec.product).floor; fl && *fl > base) base = *fl;
        p["forceAt"] = base.addSecs(qint64(j.spec.forceAfterHours) * 3600).toString(Qt::ISODate);
    }
    if (!keepOld) setPending(j.spec.product, p);
    m_db.updateJob(j.id, state, approval ? QStringLiteral("approval") : QStringLiteral("ready"), 0.6, {});
    if (!keepOld) {
        ProductRecord rec = m_db.product(j.spec.product).value_or(ProductRecord{});
        rec.name = j.spec.product;
        rec.state = ahead ? rec.state : state;   // a package fetched ahead of time is not an update for this machine yet
        m_db.upsertProduct(rec);
    }
    const QString when = until.isValid() ? QStringLiteral(" until %1").arg(until.toString(QStringLiteral("yyyy-MM-dd HH:mm"))) : QString();
    log(QStringLiteral("info"), j.spec.product,
        reason == u"attended" ? QStringLiteral("%1 is downloaded and verified; its installer needs you: start it from the agent window").arg(j.spec.version)
        : approval ? QStringLiteral("%1 is downloaded and verified; waiting for approval to install it").arg(j.spec.version)
        : ahead  ? QStringLiteral("%1 is downloaded and verified ahead of time (%2); it installs when it becomes this machine's target").arg(j.spec.version, reason == u"next" ? QStringLiteral("announced") : QStringLiteral("rollout not reached yet"))
                 : QStringLiteral("%1 is downloaded and verified; installing waits for %2%3").arg(j.spec.version, reason == u"window" ? QStringLiteral("the maintenance window") : QStringLiteral("its scheduled time"), when));
    QJsonObject ev = p;
    ev["product"] = j.spec.product;
    if (approval) {
        queueReport(j, QStringLiteral("awaiting-approval"), {});
        ev["notify"] = mode == u"ask";
        emit event(QStringLiteral("approvalNeeded"), ev);
    } else if (!ahead) {
        emit event(QStringLiteral("updateReady"), ev);
    }
    emit event(QStringLiteral("jobFinished"), {{"job", j.id}, {"product", j.spec.product}, {"kind", j.spec.kind}, {"version", j.spec.version}, {"ok", true},
                                               {"state", state}, {"error", QString()}, {"seconds", j.clock.elapsedMs() / 1000.0}});
    m_job.reset();
    armDueTimer();
    maybeQueueState();
    emit event(QStringLiteral("stateChanged"), status());
    pump();
    if (!busy()) emit idle();
}

// Starts a held attended installer in the signed-in user's session. It is verified again first; Updraft cannot see how the
// vendor's installer ends, so nothing is recorded as installed.
void AgentEngine::acceptLicense(const QString &product, const QString &licence)
{
    if (m_acceptedLicenses[product].contains(licence)) return;
    m_acceptedLicenses[product] << licence;
    log(QStringLiteral("info"), product, QStringLiteral("licence \"%1\" accepted by a signed command").arg(licence));
}

bool AgentEngine::launchInstaller(const QString &product, const QString &version, QString *err)
{
    const QJsonObject p = pending(product);
    const auto fail = [&](const QString &m) { if (err) *err = m; return false; };
    if (p.value(u"reason").toString() != u"attended" || (!version.isEmpty() && p.value(u"version").toString() != version))
        return fail(QStringLiteral("no attended installer of %1 is waiting").arg(product));
    if (m_config.scope != Scope::User) return fail(QStringLiteral("an installer with a window can only be started by the per-user agent, not a system service"));
    const ProductConfig *pc = productConfig(product);
    const auto v = Version::parse(p.value(u"version").toString());
    if (!pc || !v) return fail(QStringLiteral("unknown product"));
    const QString file = cachePath(product, v->toString());
    // the signed manifest's description of the file was saved with the hold; it is parsed as strictly as the manifest itself
    const QJsonObject ext = p.value(u"external").toObject();
    std::string perr;
    const auto spec = InstallerSpec::fromJson(QtJson::fromQt(ext.value(u"installer")), &perr);
    if (!spec) return fail(QStringLiteral("the held installer description is invalid: %1").arg(q(perr)));
    Artifact art;
    art.sha256 = ext.value(u"sha256").toString().toStdString();
    art.size = qint64(ext.value(u"size").toDouble());
    art.url = ext.value(u"url").toString().toStdString();
    art.installer = *spec;
    const QString why = externalRefusal(art, product);
    if (!why.isEmpty()) return fail(why);
    const ExternalResult r = ExternalInstaller::launch(*spec, file, q(art.sha256), art.size, m_config.platform.section(u'-', 0, 0));
    if (!r.ok) return fail(r.error);
    QJsonObject np = p;
    np["launchedAt"] = m_now().toString(Qt::ISODate);
    setPending(product, np);
    log(QStringLiteral("info"), product, QStringLiteral("started the %1 installer; Updraft cannot see how it ends").arg(v->toString()));
    return true;
}

bool AgentEngine::approve(const QString &product, const QString &version, const QString &when, QString *err)
{
    QJsonObject p = pending(product);
    if (p.isEmpty()) { if (err) *err = QStringLiteral("nothing of %1 is waiting for approval").arg(product); return false; }
    const QString v = version.isEmpty() ? p.value(u"version").toString() : version;
    if (p.value(u"version").toString() != v) {
        if (err) *err = QStringLiteral("%1 %2 is not waiting for approval (%3 is)").arg(product, v, p.value(u"version").toString());
        return false;
    }
    if (const QString r = p.value(u"reason").toString(); r == u"rollout" || r == u"next") {
        if (err) *err = QStringLiteral("%1 %2 is downloaded ahead of time and is not this machine's update yet; to install it anyway use: agent install %1 %2").arg(product, v);
        return false;
    }
    if (when == u"now" || when.isEmpty()) {
        if (const QDateTime fl = m_targetInfo.value(product).nextAllowedByPublisher(m_now()); fl > m_now())
            log(QStringLiteral("info"), product, QStringLiteral("installing %1 now although the publisher scheduled it for %2 (a manual install)").arg(v, fl.toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
        if (!install(product, v, err)) return false;   // a manual job: runs at once, outside any maintenance window
        p["approved"] = true;
        p["when"] = QStringLiteral("now");
        setPending(product, p);
        log(QStringLiteral("info"), product, QStringLiteral("%1 approved: installing now").arg(v));
        return true;
    }
    if (when == u"window") {
        const ProductConfig *pc = productConfig(product);
        if (!m_config.maintenanceWindow.enabled && m_config.installSchedule.empty() && !(pc && !pc->installSchedule.empty())) {
            if (err) *err = QStringLiteral("no maintenance window or install schedule is configured; install it now instead");
            return false;
        }
        p["approved"] = true;
        p["when"] = QStringLiteral("window");
        setPending(product, p);
        log(QStringLiteral("info"), product, QStringLiteral("%1 approved: installing in the next maintenance window").arg(v));
        reevaluate();
        emit event(QStringLiteral("stateChanged"), status());
        return true;
    }
    // a time the user picked: install then, but never before the publisher's own date
    if (const auto at = QtTime::fromStd(InstallSchedule::parseTime(when.toStdString()))) {
        if (*at > m_now().addYears(1)) { if (err) *err = QStringLiteral("that is more than a year away"); return false; }
        p["approved"] = true;
        p["when"] = at->toString(Qt::ISODate);
        setPending(product, p);
        const QDateTime floor = m_targetInfo.value(product).nextAllowedByPublisher(m_now());
        log(QStringLiteral("info"), product, QStringLiteral("%1 approved: installing at %2%3").arg(v, at->toString(QStringLiteral("yyyy-MM-dd HH:mm")),
            floor > *at ? QStringLiteral(" (not before %1, the publisher's date)").arg(floor.toString(QStringLiteral("yyyy-MM-dd HH:mm"))) : QString()));
        reevaluate();
        emit event(QStringLiteral("stateChanged"), status());
        return true;
    }
    if (err) *err = QStringLiteral("when must be \"now\", \"window\" or a date and time like 2026-12-20T02:00");
    return false;
}

bool AgentEngine::skip(const QString &product, const QString &version, QString *err)
{
    if (!productConfig(product)) { if (err) *err = QStringLiteral("unknown product '%1'").arg(product); return false; }
    const QJsonObject p = pending(product);
    const QString v = version.isEmpty() ? p.value(u"version").toString() : version;
    if (!Version::parse(v)) { if (err) *err = QStringLiteral("which version? nothing is waiting for approval"); return false; }
    m_db.setSetting(QStringLiteral("skip.") + product, v);
    if (p.value(u"version").toString() == v) {
        setPending(product, {});
        ProductRecord rec = m_db.product(product).value_or(ProductRecord{});
        rec.name = product;
        if (rec.state == u"awaiting-approval") rec.state = QStringLiteral("idle");
        m_db.upsertProduct(rec);
    }
    log(QStringLiteral("info"), product, QStringLiteral("version %1 skipped; a newer version will be offered again").arg(v));
    pruneCache(product);
    emit event(QStringLiteral("stateChanged"), status());
    return true;
}

void AgentEngine::pruneCache(const QString &product)
{
    const QDir dir(m_config.stateDir + QStringLiteral("/cache"));
    const auto rec = m_db.product(product);
    QSet<QString> keep;
    if (rec) {
        if (!rec->installedVersion.isEmpty()) keep.insert(QFileInfo(cachePath(product, rec->installedVersion)).fileName());
        if (!rec->previousVersion.isEmpty()) keep.insert(QFileInfo(cachePath(product, rec->previousVersion)).fileName());
    }
    if (const QString waiting = pending(product).value(u"version").toString(); !waiting.isEmpty()) keep.insert(QFileInfo(cachePath(product, waiting)).fileName());
    const auto files = dir.entryInfoList({product + u"-*.upkg"}, QDir::Files, QDir::Time);   // newest first
    int extra = std::max(0, m_config.keepPackages - int(keep.size()));
    // the glob also matches other products whose name starts with this one ("app" vs "app-helper"): only touch
    // <product>-<version>-<platform>.upkg
    const QString head = product + u'-', tail = u'-' + m_config.platform + QStringLiteral(".upkg");
    for (const QFileInfo &f : files) {
        const QString n = f.fileName();
        if (!n.startsWith(head) || !n.endsWith(tail) || !Version::parse(n.mid(head.size(), n.size() - head.size() - tail.size()))) continue;
        if (keep.contains(f.fileName())) continue;
        if (extra-- > 0) continue;
        QFile::remove(f.filePath());
    }
}

// ---------------------------------------------------------------- introspection

QJsonArray AgentEngine::products() const
{
    QJsonArray a;
    for (const ProductConfig &pc : m_config.products) {
        const auto rec = m_db.product(pc.name);
        QJsonObject o{{"name", pc.name}, {"channel", rec && !rec->channel.isEmpty() ? rec->channel : pc.channel},
                      {"installed", rec ? rec->installedVersion : QString()}, {"previous", rec ? rec->previousVersion : QString()},
                      {"state", rec ? rec->state : QStringLiteral("idle")}};
        if (m_lastResolution.contains(pc.name)) {
            const Resolution &r = m_lastResolution[pc.name];
            static const char *names[] = {"none", "install", "upgrade", "downgrade", "blocked"};
            // The resolution is from the last check; what is installed may have changed since (a job has just
            // installed the target). Compare the target with what is installed now, so the list never says
            // "update available" for the version that is already there.
            Resolution::Action action = r.action;
            const auto installed = rec && !rec->installedVersion.isEmpty() ? Version::parse(rec->installedVersion) : std::nullopt;
            if (r.target && action != Resolution::Action::Blocked)
                action = !installed ? Resolution::Action::Install
                       : *installed == *r.target ? Resolution::Action::None
                       : *installed < *r.target ? Resolution::Action::Upgrade : Resolution::Action::Downgrade;
            o["action"] = QString::fromLatin1(names[int(action)]);
            if (r.target) o["target"] = q(r.target->toString());
            o["reason"] = q(r.reason);
        }
        o["installMode"] = installModeFor(pc.name);
        if (const QJsonObject p = pending(pc.name); !p.isEmpty()) o["pending"] = p;
        if (const QString s = m_db.setting(QStringLiteral("skip.") + pc.name).toString(); !s.isEmpty()) o["skipped"] = s;
        a.append(o);
    }
    return a;
}

QJsonObject AgentEngine::status() const
{
    QJsonObject o{{"paused", m_paused}, {"checking", m_checking}, {"queued", int(m_queue.size())},
                  {"state", m_job ? QStringLiteral("working") : (m_checking ? QStringLiteral("checking") : QStringLiteral("idle"))},
                  {"machineId", m_config.machineId}, {"platform", m_config.platform}};
    if (const auto serial = m_db.currentPolicySerial()) o["policySerial"] = double(*serial);
    if (m_lastCheck.isValid()) o["lastCheck"] = m_lastCheck.toString(Qt::ISODate);
    if (!m_lastCheckError.isEmpty()) o["lastCheckError"] = m_lastCheckError;
    if (const QString d = deferralReason(); !d.isEmpty()) o["deferred"] = d;
    o["maintenanceWindow"] = m_config.maintenanceWindow.enabled;
    o["source"] = m_source->describe();   // never the credentials
    if (!m_config.report.url.isEmpty()) o["reportsQueued"] = m_db.pendingReportCount();
    if (m_job) o["job"] = QJsonObject{{"id", m_job->id}, {"product", m_job->spec.product}, {"kind", m_job->spec.kind}, {"version", m_job->spec.version}, {"phase", m_job->phase}};
    return o;
}

QJsonArray AgentEngine::history(int limit) const
{
    QJsonArray a;
    for (const EventRecord &e : m_db.recentEvents(limit))
        a.append(QJsonObject{{"ts", e.ts.toString(Qt::ISODate)}, {"level", e.level}, {"product", e.product}, {"message", e.message}});
    return a;
}

QJsonArray AgentEngine::jobs(int limit) const
{
    QJsonArray a;
    for (const JobRecord &j : m_db.recentJobs(limit)) {
        QJsonObject o{{"job", j.id}, {"product", j.product}, {"kind", j.kind}, {"from", j.fromVer}, {"version", j.toVer},
                      {"state", j.state}, {"phase", j.phase}, {"progress", j.progress}, {"error", j.error},
                      {"started", j.started.toString(Qt::ISODateWithMs)}, {"seconds", j.seconds()}};
        if (j.finished.isValid()) o["finished"] = j.finished.toString(Qt::ISODateWithMs);
        a.append(o);
    }
    return a;
}

} // namespace updraft::agent
