#include "updraft/agent/AgentEngine.h"
#include "updraft/base/Fs.h"
#include "updraft/uds/Files.h"
#include "updraft/io/QtHttpClient.h"
#include "updraft/agent/ReportFacts.h"
#include "updraft/agent/PackageCache.h"
#include "updraft/agent/HoldRule.h"
#include "updraft/agent/InstallGate.h"
#include "updraft/agent/PolicyTarget.h"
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
#include <set>
#include <filesystem>
#include <QFile>
#include <QMetaObject>
#include <QNetworkInformation>
#include <QNetworkReply>
#include <QCoreApplication>
#include <QNetworkProxy>
#include "updraft/io/QtScheduler.h"
#include "updraft/base/Process.h"
#include "updraft/base/Platform.h"
#include <QRandomGenerator>
#include <QStorageInfo>
#include <thread>

namespace updraft::agent {

// StateDb's records in Qt types, until this engine is split into std classes.
struct QtProduct {
    QString name;
    QString installDir;
    QString channel = QStringLiteral("stable");
    QString installedVersion;
    QString previousVersion;
    QString state = QStringLiteral("idle");

    static QtProduct from(const ProductRecord &r)
    {
        return {QtText::fromStd(r.name), QtText::fromStd(r.installDir), QtText::fromStd(r.channel), QtText::fromStd(r.installedVersion),
                QtText::fromStd(r.previousVersion), QtText::fromStd(r.state)};
    }
    ProductRecord toStd() const
    {
        return {name.toStdString(), installDir.toStdString(), channel.toStdString(), installedVersion.toStdString(), previousVersion.toStdString(),
                state.toStdString(), std::nullopt};
    }
};

struct QtJob {
    int id = 0;
    QString product, kind, fromVer, toVer, state;
    double progress = 0;
    QString phase, error;
    QDateTime started, finished;
    double seconds = -1;

    static QtJob from(const JobRecord &r)
    {
        return {r.id, QtText::fromStd(r.product), QtText::fromStd(r.kind), QtText::fromStd(r.fromVer), QtText::fromStd(r.toVer), QtText::fromStd(r.state),
                r.progress, QtText::fromStd(r.phase), QtText::fromStd(r.error), time(r.started), time(r.finished), r.seconds()};
    }
    static QDateTime time(const std::optional<base::TimePoint> &t) { return t ? QtTime::fromStd(*t).toUTC() : QDateTime(); }
};

class QtState {
public:
    explicit QtState(StateDb &db) : m_db(db) {}

    bool open(const QString &path) { return m_db.open(path.toStdString()); }
    QString lastError() const { return QtText::fromStd(m_db.lastError()); }
    // A QVariant as the agent reads settings (toString, toByteArray, toLongLong); invalid when absent.
    QVariant setting(const QString &key) const { return QtText::fromStd(m_db.setting(key.toStdString())); }
    bool setSetting(const QString &key, const QVariant &value) { return m_db.setSetting(key.toStdString(), value.toString().toStdString()); }
    bool addEvent(const QString &level, const QString &product, const QString &message)
    {
        return m_db.addEvent(level.toStdString(), product.toStdString(), message.toStdString());
    }
    std::optional<QtProduct> product(const QString &name) const
    {
        const auto r = m_db.product(name.toStdString());
        return r ? std::optional<QtProduct>(QtProduct::from(*r)) : std::nullopt;
    }
    bool upsertProduct(const QtProduct &p) { return m_db.upsertProduct(p.toStd()); }
    QByteArray currentPolicyJson() const { return QByteArray::fromStdString(m_db.currentPolicyJson()); }
    StateDb::PolicyStore storePolicy(qint64 serial, const QByteArray &json, const QString &etag)
    {
        return m_db.storePolicy(serial, json.toStdString(), etag.toStdString());
    }
    int createJob(const QString &product, const QString &kind, const QString &from, const QString &to)
    {
        return m_db.createJob(product.toStdString(), kind.toStdString(), from.toStdString(), to.toStdString());
    }
    bool updateJob(int id, const QString &state, const QString &phase = {}, double progress = 0, const QString &error = {})
    {
        return m_db.updateJob(id, state.toStdString(), phase.toStdString(), progress, error.toStdString());
    }
    QList<QtJob> jobsInState(const QString &state) const { return jobs(m_db.jobsInState(state.toStdString())); }
    QList<QtJob> recentJobs(int limit) const { return jobs(m_db.recentJobs(limit)); }
    double typicalJobSeconds(const QString &product) const { return m_db.typicalJobSeconds(product.toStdString()); }
    QDateTime lastInstalled(const QString &product, const QString &version) const
    {
        return QtJob::time(m_db.lastInstalled(product.toStdString(), version.toStdString()));
    }
    // The database keeps kind, target and meta of each entry (not the section).
    InstallLog installLog(const QString &product, const QString &version) const
    {
        InstallLog out;
        for (const InstallLogRow &r : m_db.installLog(product.toStdString(), version.toStdString())) out.push_back({r.kind, r.target, r.meta, {}});
        return out;
    }
    bool replaceInstallLog(const QString &product, const QString &version, const InstallLog &log)
    {
        std::vector<InstallLogRow> rows;
        for (const InstallLogEntry &e : log) rows.push_back({e.kind, e.target, e.meta});
        return m_db.replaceInstallLog(product.toStdString(), version.toStdString(), rows);
    }
    bool clearInstallLog(const QString &product, const QString &version) { return m_db.clearInstallLog(product.toStdString(), version.toStdString()); }

private:
    static QList<QtJob> jobs(const std::vector<JobRecord> &rows)
    {
        QList<QtJob> out;
        for (const JobRecord &r : rows) out.append(QtJob::from(r));
        return out;
    }

    StateDb &m_db;
};

QtState AgentEngine::qtState() const { return QtState(m_db); }

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }   // the manifest's std strings, for Qt code
// The engine as fleet commands see it.
class EngineCommands : public CommandTarget {
public:
    explicit EngineCommands(AgentEngine &e) : m_e(e) {}
    void checkNow() override { m_e.checkNow(); }
    void setPaused(bool paused) override { m_e.setPaused(paused); }
    std::string deferralReason() const override { return m_e.deferralReason().toStdString(); }
    std::vector<std::string> productNames() const override
    {
        std::vector<std::string> n;
        for (const ProductConfig &p : m_e.config().products) n.push_back(p.name);
        return n;
    }
    void acceptLicense(const std::string &product, const std::string &licence) override { m_e.acceptLicense(q(product), q(licence)); }
    bool install(const std::string &product, const std::string &version) override { QString err; return m_e.install(q(product), q(version), &err); }
    bool rollback(const std::string &product, const std::string &version) override { QString err; return m_e.rollback(q(product), q(version), &err); }
private:
    AgentEngine &m_e;
};

struct Has {
    static bool item(const std::vector<std::string> &v, const std::string &x) { return std::find(v.begin(), v.end(), x) != v.end(); }
};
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
    void detail(const std::string &l) override { onDetail(QString::fromStdString(l)); }
    void progress(int i, int n, const std::string &d) override { onProgress(i, n, QString::fromStdString(d)); }
    void stepProgress(std::int64_t done, std::int64_t total, const std::string &item) override { if (onStep) onStep(done, total, QString::fromStdString(item)); }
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
    std::thread thread;           // the install worker, then the health check; joined before the job goes away
    std::atomic<bool> stopHealth{false};   // set when the engine goes away mid-check

    ~Job() { joinWorker(); }
    void joinWorker() { if (thread.joinable()) thread.join(); }
};

namespace {

// The report outbox's store: the reports table of the agent's state db.
class StateDbReportStore final : public ReportOutbox::Store {
public:
    explicit StateDbReportStore(StateDb &db) : m_db(db) {}
    void add(const std::string &record, int cap) override { m_db.queueReport(record, cap); }
    std::vector<std::pair<std::int64_t, std::string>> oldest(int limit) const override
    {
        return m_db.pendingReports(limit);
    }
    void drop(const std::vector<std::int64_t> &ids) override { m_db.dropReports(ids); }
    int count() const override { return m_db.pendingReportCount(); }

private:
    StateDb &m_db;
};

} // namespace

AgentEngine::AgentEngine(AgentConfig config, QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent),
      m_config(std::move(config)),
      m_ownNam(nam ? nullptr : std::make_unique<QNetworkAccessManager>()),
      m_http(std::make_unique<io::QtHttpClient>(nam ? nam : m_ownNam.get())),
      m_client(m_config.github, *m_http),
      m_scheduler(std::make_unique<io::QtScheduler>()),
      m_downloads(*m_http, *m_scheduler, &m_db),
      m_timer(*m_scheduler),
      m_dueTimer(*m_scheduler),
      m_selfConfirm(*m_scheduler),
      m_swapPoll(*m_scheduler)
{
    if (const auto &px = m_config.proxy) {
        const auto type = px->type == ProxySpec::Type::Socks5 ? QNetworkProxy::Socks5Proxy : QNetworkProxy::HttpProxy;
        (nam ? nam : m_ownNam.get())->setProxy(QNetworkProxy(type, QString::fromStdString(px->host), quint16(px->port),
                                                             QString::fromStdString(px->user), QString::fromStdString(px->password)));
    }
    m_outbox = makeOutbox(nam ? nam : m_ownNam.get());
    {
        auto o = m_downloads.options();
        o.maxBytesPerSec = m_config.maxBytesPerSec;
        m_downloads.setOptions(o);
    }
    m_metered = [] {
        static const bool loaded = QNetworkInformation::loadDefaultBackend();   // platform backend; may be unavailable
        return loaded && QNetworkInformation::instance() && QNetworkInformation::instance()->isMetered();
    };
    m_source = m_config.source.kind == "https"
        ? ReleaseSource::staticHost(m_config.source.url, m_config.source.authorization, *m_http,
                                    m_config.github.userAgent)
        : ReleaseSource::gitHub(m_client, m_config.policyRepo, m_config.policyRef);
    m_downloads.setRequestFactory([this](const std::string &u) { return m_source->downloadRequest(u); });
    m_timer.setCallback([this] { if (!m_paused) checkNow(); scheduleNext(); });
    m_dueTimer.setCallback([this] { reevaluate(); armDueTimer(); });
    m_selfConfirm.setCallback([this] { confirmSwap(); });
    m_swapPoll.setCallback([this] { pollSwap(); });
    m_swapPoll.setRepeating(true);

    DownloadManager::Events events;
    events.progress = [this](const DownloadProgress &p) {
        if (!m_job || m_job->downloadId != p.id) return;
        const double f = p.total > 0 ? double(p.received) / double(p.total) : 0;
        QJsonObject extra{{"bytes", double(p.received)}, {"total", double(p.total)}, {"rate", p.bytesPerSec}};
        if (p.bytesPerSec > 0 && p.total > 0) extra["eta"] = double(p.total - p.received) / p.bytesPerSec;
        progress(*m_job, QStringLiteral("download"), f, QStringLiteral("Downloading %1").arg(m_job->artifact.asset), extra);
    };
    events.finished = [this](int id, const std::string &) {
        if (!m_job || m_job->downloadId != id || m_job->phase != u"download") return;
        if (!m_job->deltaPath.isEmpty()) { finishDelta(*m_job); return; }
        phasePreflight(*m_job);
    };
    events.failed = [this](int id, const base::Error &error) {
        const Error e(error);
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
    };
    m_downloads.setEvents(std::move(events));
}

AgentEngine::~AgentEngine()
{
    if (m_job) {
        m_job->cancel = true;
        m_job->stopHealth = true;
        m_job->joinWorker();
    }
}

const ProductConfig *AgentEngine::productConfig(const QString &name) const
{
    for (const ProductConfig &p : m_config.products) if (q(p.name) == name) return &p;
    return nullptr;
}

QString AgentEngine::cachePath(const QString &product, const QString &version) const
{
    return QString::fromStdString(packageCache().path(product.toStdString(), version.toStdString()));
}

PackageCache AgentEngine::packageCache() const
{
    return PackageCache(m_config.stateDir + "/cache", m_config.platform);
}

void AgentEngine::log(const QString &level, const QString &product, const QString &message)
{
    qtState().addEvent(level, product, message);
    emit event(QStringLiteral("log"), {{"level", level}, {"product", product}, {"message", message}});
}

bool AgentEngine::start(QString *err)
{
    if (m_config.machineId.empty()) m_config.machineId = base::Platform::machineId();
    if (m_config.platform.empty()) m_config.platform = base::Platform::currentPlatformId();
    // The state directory holds the package cache, journal backups and the self-update hand-off, all of which this
    // (usually privileged) process later trusts: it must be ours alone.
    QString why;
    if (!makePrivateDir(q(m_config.stateDir), 0700, &why)) { if (err) *err = QStringLiteral("unsafe state directory: %1").arg(why); return false; }
    if (!QDir().mkpath(q(m_config.stateDir + "/cache"))) { if (err) *err = QStringLiteral("cannot create %1").arg(q(m_config.stateDir)); return false; }
    if (!qtState().open(dbPath())) { if (err) *err = qtState().lastError(); return false; }
    for (const ProductConfig &p : m_config.products) {
        if (qtState().product(q(p.name))) continue;
        QtProduct r;
        r.name = q(p.name);
        r.channel = q(p.channel);
        r.installDir = q(p.installDir);
        qtState().upsertProduct(r);
    }
    recoverInterrupted();
    m_started = true;
    for (const ProductConfig &p : m_config.products) {
        const QString bad = qtState().setting(QStringLiteral("self.bad.") + q(p.name)).toString();
        if (p.self && !bad.isEmpty()) m_failedTarget.insert(q(p.name), bad);   // an automatic self-rollback is not retried on its own
    }
    checkSwap();
    m_timer.start(std::chrono::milliseconds(m_config.startupDelayMs));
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
    const SwapDir dir(SwapDir::forStateDir(m_config.stateDir));
    if (const auto st = dir.readState(); st && !Phases::isTerminal(st->phase)) { failJob(QStringLiteral("install"), QStringLiteral("a self-update is already in progress")); return; }
    QString err;
    if (!prepareSwapDir(dir, &err)) { failJob(QStringLiteral("install"), err); return; }
    std::string werr;
    if (!dir.writePlan(swapPlan(j, mode), &werr) || !dir.writeState(SwapState{}, &werr)) { QDir(q(dir.path)).removeRecursively(); failJob(QStringLiteral("install"), q(werr)); return; }
    if (!startSwapHelper(dir)) {
        QDir(q(dir.path)).removeRecursively();
        failJob(QStringLiteral("install"), QStringLiteral("cannot start the self-update helper"));
        return;
    }
    qtState().updateJob(j.id, QStringLiteral("handedoff"), QStringLiteral("install"), 0.5, {});
    log(QStringLiteral("info"), j.spec.product, QStringLiteral("handing %1 -> %2 to updraft-swap; restarting").arg(j.from, j.spec.version));
    const QString product = j.spec.product;
    m_job.reset();
    m_swapHold = true;
    emit event(QStringLiteral("stateChanged"), status());
    requestRestart(product);
    if (!busy()) emit idle();
}

// A fresh private swap directory with a copy of the helper: it runs from the state directory, never from the
// directory it is about to replace.
bool AgentEngine::prepareSwapDir(const swap::SwapDir &dir, QString *err) const
{
    QDir(q(dir.path)).removeRecursively();
    if (!makePrivateDir(q(dir.path), 0700, err)) return false;
#ifdef Q_OS_WIN
    const QString exe = QStringLiteral("/updraft-swap.exe");
#else
    const QString exe = QStringLiteral("/updraft-swap");
#endif
    const QString helper = m_config.swapHelper.empty() ? QCoreApplication::applicationDirPath() + exe : q(m_config.swapHelper);
    if (!QFile::copy(helper, q(dir.helperCopy()))) { *err = QStringLiteral("cannot copy the self-update helper %1").arg(helper); return false; }
    QFile::setPermissions(q(dir.helperCopy()), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return true;
}

swap::SwapPlan AgentEngine::swapPlan(const Job &j, const QString &mode) const
{
    const ProductConfig *pc = productConfig(j.spec.product);
    swap::SwapPlan plan;
    plan.product = j.spec.product.toStdString();
    plan.package = j.pkgPath.toStdString();
    plan.sha256 = j.artifact.sha256;
    plan.instDir = pc->installDir;
    plan.from = j.from.toStdString();
    plan.to = j.spec.version.toStdString();
    plan.mode = mode.toStdString();
    plan.agentPid = m_config.selfAgentPid == 0 ? QCoreApplication::applicationPid() : std::max<qint64>(0, m_config.selfAgentPid);
    plan.restartCommand = m_config.selfRestartCommand.empty() ? ServiceUnit::defaultRestartCommand(m_config.scope) : m_config.selfRestartCommand;
    plan.stopCommand = m_config.selfStopCommand.empty() ? ServiceUnit::defaultStopCommand(m_config.scope) : m_config.selfStopCommand;
    plan.confirmTimeoutMs = pc->selfSwapTimeoutMs;
    plan.system = m_config.system;
    plan.allowForeignTarget = m_config.allowForeignTarget;
    return plan;
}

bool AgentEngine::startSwapHelper(const swap::SwapDir &dir)
{
    return base::Process::startDetached(dir.helperCopy(), {"--dir", dir.path}, dir.path, nullptr);
}

// Never run a helper, or follow a plan, that someone else could have put there.
bool AgentEngine::swapDirTrusted(const swap::SwapDir &dir)
{
    QString err;
    for (const std::string &p : {dir.path, dir.plan(), dir.state(), dir.helperCopy()}) {
        if (QFileInfo::exists(q(p)) && !isTrustedPath(q(p), &err)) {
            log(QStringLiteral("error"), {}, QStringLiteral("ignoring the self-update in %1: %2").arg(q(dir.path), err));
            return false;
        }
    }
    return true;
}

void AgentEngine::checkSwap()
{
    using namespace swap;
    const SwapDir dir(SwapDir::forStateDir(m_config.stateDir));
    if (!dir.exists() || !swapDirTrusted(dir)) return;
    std::string err;
    auto st = dir.readState();
    const auto plan = dir.readPlan(&err);
    if (!st || !plan) {
        log(QStringLiteral("error"), {}, QStringLiteral("unreadable self-update state in %1 (%2); discarding it").arg(q(dir.path), q(err)));
        QDir(q(dir.path)).removeRecursively();
        return;
    }
    if (Phases::isTerminal(st->phase)) { reconcileSwap(); return; }
    if (!base::Process::isAlive(st->helperPid)) {
        if (st->phase == Phase::Planned || st->phase == Phase::Waiting) {
            // The helper never got to change anything.
            st->phase = Phase::Failed;
            st->error = "the self-update helper stopped before installing; nothing was changed";
            dir.writeState(*st, nullptr);
            reconcileSwap();
            return;
        }
        // It died mid-swap: start it again; it resumes from the recorded phase (rolling back or re-confirming).
        log(QStringLiteral("warn"), q(plan->product), QStringLiteral("the self-update helper stopped in phase %1; resuming it").arg(q(Phases::name(st->phase))));
        if (!startSwapHelper(dir))
            log(QStringLiteral("error"), q(plan->product), QStringLiteral("cannot restart %1: run it by hand with --dir %2").arg(q(dir.helperCopy()), q(dir.path)));
    }
    m_swapHold = true;
    // Only a process that *started* while the helper waits for confirmation is the new version. One that the service
    // manager restarted earlier (during the install) is the old binary and must never confirm.
    if (st->phase == Phase::Starting) {
        const ProductConfig *pc = productConfig(q(plan->product));
        m_selfConfirm.start(std::chrono::milliseconds(pc ? pc->selfConfirmMs : 30000));
    }
    m_swapPoll.start(std::chrono::milliseconds(250));
}

void AgentEngine::confirmSwap()
{
    QFile f(q(swap::SwapDir(swap::SwapDir::forStateDir(m_config.stateDir)).confirmed()));
    if (f.open(QIODevice::WriteOnly)) f.write(QByteArray::number(QCoreApplication::applicationPid()));
    log(QStringLiteral("info"), {}, QStringLiteral("this version stayed up: confirming the self-update"));
}

void AgentEngine::pollSwap()
{
    const swap::SwapDir dir(swap::SwapDir::forStateDir(m_config.stateDir));
    const auto st = dir.readState();
    if (st && !swap::Phases::isTerminal(st->phase)) return;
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
    if (!st || !plan) { QDir(q(dir.path)).removeRecursively(); return; }
    const QString product = q(plan->product);
    std::optional<QtJob> job;
    for (const QtJob &j : qtState().jobsInState(QStringLiteral("handedoff")))
        if (j.product == product && j.toVer == q(plan->to)) job = j;
    QtProduct rec = qtState().product(product).value_or(QtProduct{});
    rec.name = product;
    rec.state = QStringLiteral("idle");
    if (st->phase == Phase::Committed) recordSwapCommitted(*plan, *st, job, rec);
    else recordSwapFailed(*plan, *st, job);
    for (const std::string &w : st->warnings) log(QStringLiteral("warn"), product, q(w));
    qtState().upsertProduct(rec);
    QDir(q(dir.path)).removeRecursively();
    emit event(QStringLiteral("stateChanged"), status());
    if (m_started) pump();
}

void AgentEngine::recordSwapCommitted(const swap::SwapPlan &plan, const swap::SwapState &st, const std::optional<QtJob> &job, QtProduct &rec)
{
    const QString product = q(plan.product), from = q(plan.from), to = q(plan.to);
    const InstallLog oldLog = from.isEmpty() ? InstallLog() : qtState().installLog(product, from);
    qtState().replaceInstallLog(product, to, st.installLog);
    if (!from.isEmpty() && from != to) {
        cleanupStaleFiles(product, oldLog, st.installLog);
        qtState().clearInstallLog(product, from);
        rec.previousVersion = from;
    }
    rec.installedVersion = to;
    qtState().setSetting(QStringLiteral("self.bad.") + product, QString());
    m_failedTarget.remove(product);
    if (job) qtState().updateJob(job->id, QStringLiteral("succeeded"), QStringLiteral("done"), 1.0, {});
    log(QStringLiteral("info"), product, QStringLiteral("self-update to %1 confirmed").arg(to));
    emit event(QStringLiteral("selfUpdateConfirmed"), {{"product", product}, {"version", to}});
}

void AgentEngine::recordSwapFailed(const swap::SwapPlan &plan, const swap::SwapState &st, const std::optional<QtJob> &job)
{
    const QString product = q(plan.product), to = q(plan.to), error = q(st.error);
    const bool rolledBack = st.phase == swap::Phase::RolledBack;
    if (rolledBack) {
        // An automatic retry would only loop: remember the bad version across restarts until someone asks for it.
        qtState().setSetting(QStringLiteral("self.bad.") + product, to);
        m_failedTarget.insert(product, to);
    }
    if (job) qtState().updateJob(job->id, rolledBack ? QStringLiteral("rolledback") : QStringLiteral("failed"), QStringLiteral("install"), 0, error);
    log(QStringLiteral("error"), product, QStringLiteral("self-update to %1 %2: %3").arg(to, rolledBack ? QStringLiteral("was rolled back") : QStringLiteral("failed"), error));
    emit event(QStringLiteral("selfUpdateFailed"), {{"product", product}, {"version", to}, {"error", error}});
}

void AgentEngine::scheduleNext()
{
    double base = m_config.checkIntervalMinutes * 60000.0;
    // Waiting for an unmetered network: look again soon rather than a whole interval later. (A maintenance window or a
    // schedule needs no network: the due timer wakes the agent when it opens.)
    if (const QString d = deferralReason(); d == u"metered connection") base = std::min(base, 15 * 60000.0);
    const double j = m_config.jitterPercent / 100.0;
    const double factor = 1.0 + (QRandomGenerator::global()->generateDouble() * 2 - 1) * j;
    m_timer.start(std::chrono::milliseconds(std::int64_t(std::min<double>(base * factor, 2.0e9))));
}

void AgentEngine::recoverInterrupted()
{
    for (const QtJob &j : qtState().jobsInState(QStringLiteral("running"))) {
        const QString backup = QtText::fromStd(uds::Journal::backupDirFor(m_config.stateDir, j.id));
        const uds::RollbackReport rep = uds::recoverJob(&m_db, j.id, backup.toStdString());
        const QStringList warnings = QtText::fromStd(rep.warnings);
        qtState().updateJob(j.id, rep.ok ? QStringLiteral("rolledback") : QStringLiteral("failed"), QStringLiteral("recovered"), 0,
                       rep.ok ? QStringLiteral("interrupted by a restart; changes were rolled back") : warnings.join(QStringLiteral("; ")));
        if (rep.ok) { m_db.clearJournal(j.id); QDir(backup).removeRecursively(); }
        log(rep.ok ? QStringLiteral("warn") : QStringLiteral("error"), j.product,
            QStringLiteral("job %1 (%2 -> %3) was interrupted; %4").arg(j.id).arg(j.fromVer, j.toVer, rep.ok ? QStringLiteral("rolled back") : QStringLiteral("rollback incomplete: ") + warnings.join(u';')));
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
    const QByteArray etag = qtState().currentPolicyJson().isEmpty() ? QByteArray() : qtState().setting(QStringLiteral("policy.etag")).toByteArray();
    m_source->fetchPolicyFile(m_config.policyPath, etag.toStdString(), [this](base::Result<FetchedFile> doc) { onPolicyFetched(std::move(doc)); });
}

void AgentEngine::finishCheck()
{
    flushReports();   // anything queued while the server was unreachable
    m_checking = false;
    m_lastCheck = QDateTime::currentDateTimeUtc();
    emit event(QStringLiteral("stateChanged"), status());
    pump();
    if (!busy()) emit idle();
}

void AgentEngine::failCheck(const QString &level, const QString &message)
{
    m_lastCheckError = message;
    log(level, {}, message);
    finishCheck();
}

void AgentEngine::useStoredPolicy()
{
    if (const auto stored = Policy::fromJson(QtBytes::view(qtState().currentPolicyJson()))) applyPolicy(*stored);
    finishCheck();
}

void AgentEngine::onPolicyFetched(base::Result<FetchedFile> doc)
{
    if (!doc.ok()) {
        m_lastCheckError = q(doc.error().message);
        log(QStringLiteral("warn"), {}, QStringLiteral("policy check failed: %1").arg(m_lastCheckError));
        finishCheck();
        return;
    }
    if (doc->notModified) { useStoredPolicy(); return; }
    const QByteArray bytes = QByteArray::fromStdString(doc->bytes), etag = QByteArray::fromStdString(doc->etag);
    m_source->fetchPolicyFile(m_config.policyPath + ".sig", {}, [this, bytes, etag](base::Result<FetchedFile> sig) {
        if (!sig.ok()) { failCheck(QStringLiteral("error"), QStringLiteral("policy signature unavailable: %1").arg(q(sig.error().message))); return; }
        acceptPolicy(bytes, QByteArray::fromStdString(sig->bytes), etag);
    });
}

// The signature is checked over the raw bytes before they are parsed; a policy that fails never replaces the last good one.
void AgentEngine::acceptPolicy(const QByteArray &bytes, const QByteArray &sig, const QByteArray &etag)
{
    const QString bad = QtBytes::text(SignedDocument::verify(QtBytes::view(bytes), QtBytes::view(sig), m_config.publicKey));
    if (!bad.isEmpty()) { failCheck(QStringLiteral("error"), QStringLiteral("policy rejected: %1").arg(bad)); return; }
    std::string perr;
    const auto policy = Policy::fromJson(QtBytes::view(bytes), &perr);
    if (!policy) { failCheck(QStringLiteral("error"), QStringLiteral("policy is invalid: %1").arg(q(perr))); return; }
    storeAndApply(*policy, bytes, etag);
}

void AgentEngine::storeAndApply(const Policy &policy, const QByteArray &bytes, const QByteArray &etag)
{
    const auto rejected = [this](const QString &why) {
        m_lastCheckError = why;
        log(QStringLiteral("error"), {}, why);
        useStoredPolicy();
    };
    switch (qtState().storePolicy(policy.serial, bytes, QString::fromLatin1(etag))) {
    case StateDb::PolicyStore::Stored:
        qtState().setSetting(QStringLiteral("policy.etag"), etag);
        log(QStringLiteral("info"), {}, QStringLiteral("policy serial %1 accepted").arg(policy.serial));
        emit event(QStringLiteral("policyUpdated"), {{"serial", double(policy.serial)}});
        applyPolicy(policy);
        finishCheck();
        return;
    case StateDb::PolicyStore::Unchanged:
        qtState().setSetting(QStringLiteral("policy.etag"), etag);
        applyPolicy(policy);
        finishCheck();
        return;
    case StateDb::PolicyStore::RejectedOlder:
        rejected(QStringLiteral("policy serial %1 is older than the one already applied: ignored (rollback attack?)").arg(policy.serial));
        return;
    case StateDb::PolicyStore::RejectedConflict:
        rejected(QStringLiteral("policy serial %1 changed content without a new serial: ignored").arg(policy.serial));
        return;
    default:
        m_lastCheckError = QStringLiteral("cannot store the policy: %1").arg(qtState().lastError());
        finishCheck();
    }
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

QDateTime AgentEngine::publisherNext(const QString &product, const QDateTime &now) const
{
    const base::TimePoint t = m_targetInfo.value(product).nextAllowed(QtTime::toStd(now));
    return t == QtTime::toStd(now) ? now : QtTime::fromStd(t);
}

AgentEngine::Gate AgentEngine::installGate(const QString &product, const QJsonObject &p) const
{
    const auto time = [](const QDateTime &t) { return t.isValid() ? std::optional(QtTime::toStd(t)) : std::nullopt; };
    const ProductConfig *pc = productConfig(product);
    const QDateTime now = m_now();
    const PolicyTarget ti = m_targetInfo.value(product);
    InstallGate::Inputs in;
    in.now = QtTime::toStd(now);
    in.publisherNext = time(publisherNext(product, now));
    in.automatic = installModeFor(product) == u"auto";
    in.approved = p.value(u"approved").toBool();
    in.since = time(QDateTime::fromString(p.value(u"since").toString(), Qt::ISODate));
    in.floor = ti.floor;
    in.forceAfterHours = ti.forceAfterHours;
    in.chosen = time(QDateTime::fromString(p.value(u"when").toString(), Qt::ISODate));
    in.schedule = pc && !pc->installSchedule.empty() ? &pc->installSchedule : &m_config.installSchedule;
    in.window = &m_config.maintenanceWindow;
    const InstallGate::Result r = InstallGate::decide(in);
    return {QString::fromStdString(r.reason), r.until ? QtTime::fromStd(*r.until) : QDateTime()};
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
    QtProduct rec = qtState().product(product).value_or(QtProduct{});
    rec.name = product;
    rec.state = g.reason == u"approval" ? QStringLiteral("awaiting-approval") : QStringLiteral("ready");
    qtState().upsertProduct(rec);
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
        const QDateTime d = QDateTime::fromString(pending(q(pc.name)).value(u"installAt").toString(), Qt::ISODate);
        if (d.isValid() && (!next.isValid() || d < next)) next = d;
    }
    if (!next.isValid()) return;
    // a little late rather than a little early (a timer that fires just before the time would find nothing to do);
    // at most 6 hours ahead, so a clock change or a sleep never leaves it far off: it is recomputed on every wake
    const qint64 ms = std::clamp<qint64>(m_now().msecsTo(next) + 1000, 1000, 6 * 3600 * 1000);
    m_dueTimer.start(std::chrono::milliseconds(ms));
}

void AgentEngine::reevaluate()
{
    if (!m_started || m_checking || m_swapHold) return;
    const auto stored = Policy::fromJson(QtBytes::view(qtState().currentPolicyJson()));
    if (stored) applyPolicy(*stored);
}

void AgentEngine::applyPolicy(const Policy &policy)
{
    const QString deferral = deferralReason();
    if (!deferral.isEmpty() && deferral != u"paused" && deferral != m_lastDeferral) log(QStringLiteral("info"), {}, QStringLiteral("automatic installs deferred: %1").arg(deferral));
    m_lastDeferral = deferral;
    const bool blocked = downloadsBlocked();
    for (const ProductConfig &pc : m_config.products) {
        const ResolveContext ctx = resolveContext(pc);
        const Resolution res = policy.resolve(ctx);
        m_lastResolution.insert(q(pc.name), res);
        if (res.action == Resolution::Action::Blocked) log(QStringLiteral("warn"), q(pc.name), QStringLiteral("blocked: %1").arg(q(res.reason)));
        const PolicyTarget ti = PolicyTarget::of(policy, ctx, res);   // when this product may install
        m_targetInfo.insert(q(pc.name), ti);
        QSet<QString> wanted;   // versions that may keep waiting for this machine
        const bool enqueued = scheduleTarget(pc, res, ti, deferral, blocked, wanted);
        if (!pc.self) scheduleFetchAhead(pc, PolicyTarget::fetchAhead(policy, ctx, res, m_failedTarget.value(q(pc.name)).toStdString()), blocked, enqueued, wanted);
        releaseUnwanted(q(pc.name), wanted);
    }
    armDueTimer();
    maybeQueueState();
}

ResolveContext AgentEngine::resolveContext(const ProductConfig &pc) const
{
    const auto rec = qtState().product(q(pc.name));
    ResolveContext ctx;
    ctx.product = pc.name;
    ctx.channel = rec && !rec->channel.isEmpty() ? rec->channel.toStdString() : pc.channel;
    ctx.platform = m_config.platform;
    ctx.machineId = m_config.machineId;
    ctx.hostGroups.insert(ctx.hostGroups.end(), m_config.hostGroups.begin(), m_config.hostGroups.end());
    if (rec && !rec->installedVersion.isEmpty()) ctx.installed = base::Version::parse(rec->installedVersion.toStdString());
    return ctx;
}

bool AgentEngine::hasJobFor(const QString &product) const
{
    if (m_job && m_job->spec.product == product) return true;
    for (const Spec &s : std::as_const(m_queue))
        if (s.product == product) return true;
    return false;
}

QString AgentEngine::jobKind(const Resolution &res)
{
    if (!res.target) return {};
    switch (res.action) {
    case Resolution::Action::Install: return QStringLiteral("install");
    case Resolution::Action::Upgrade: return QStringLiteral("update");
    case Resolution::Action::Downgrade: return QStringLiteral("rollback");
    default: return {};
    }
}

// The policy's target for this machine: queue it, or keep it waiting. Returns whether a job was queued.
bool AgentEngine::scheduleTarget(const ProductConfig &pc, const Resolution &res, const PolicyTarget &ti, const QString &deferral,
                                 bool blocked, QSet<QString> &wanted)
{
    const QString name = q(pc.name);
    const QString kind = jobKind(res);
    const QString v = res.target ? q(res.target->toString()) : QString();
    if (kind.isEmpty() || m_failedTarget.value(name) == v) return false;   // failed before: wait for a manual action or a new target
    QString err;
    if (pc.self || kind == u"rollback")   // the agent's own package and moves off a recalled version are never held, only deferred
        return deferral.isEmpty() && enqueue(Spec{name, v, kind, true}, &err);
    wanted.insert(v);
    if (blocked || qtState().setting(QStringLiteral("skip.") + name).toString() == v) return false;
    Spec spec{name, v, kind, true};
    spec.forceAfterHours = ti.forceAfterHours;
    if (!releaseHeld(name, v, ti, spec)) return false;
    return enqueue(spec, &err);
}

// The target is already downloaded (fetched ahead of time, or waiting): false while something still holds it.
bool AgentEngine::releaseHeld(const QString &product, const QString &v, const PolicyTarget &ti, Spec &spec)
{
    QJsonObject p = pending(product);
    if (p.value(u"version").toString() != v) return true;
    if (HoldRule::fetchedAhead(p.value(u"reason").toString().toStdString())) {
        p["since"] = m_now().toString(Qt::ISODate);   // the grace period starts when it can first be installed here
        p["reason"] = QString();
    }
    if (p.value(u"reason").toString() == u"attended") return false;   // waits for the user; nothing to retry
    const Gate g = installGate(product, p);
    if (!g.reason.isEmpty()) { updatePendingGate(product, p, g); return false; }
    if (!p.value(u"approved").toBool() && installModeFor(product) != u"auto")
        log(QStringLiteral("info"), product, QStringLiteral("installing %1 without approval: the publisher requires it after %2 hours").arg(v).arg(ti.forceAfterHours));
    spec.approved = true;   // released: nothing holds it any more
    return true;
}

// Fetch ahead of time: a version that is not (yet) this machine's target.
void AgentEngine::scheduleFetchAhead(const ProductConfig &pc, const std::optional<PolicyTarget::Ahead> &pre, bool blocked, bool enqueued,
                                     QSet<QString> &wanted)
{
    const QString name = q(pc.name);
    if (!pre) return;
    const QString pv = q(pre->version.toString());
    const QString why = QString::fromStdString(pre->why);
    wanted.insert(pv);
    QJsonObject p = pending(name);
    const QString pr = p.value(u"reason").toString();
    if (p.value(u"version").toString() == pv) {
        if (pr != why && HoldRule::fetchedAhead(pr.toStdString())) { p["reason"] = why; setPending(name, p); }
        return;
    }
    if (blocked || enqueued || hasJobFor(name) || qtState().setting(QStringLiteral("skip.") + name).toString() == pv) return;
    if (!p.isEmpty() && !HoldRule::fetchedAhead(pr.toStdString())) return;
    Spec spec{name, pv, QStringLiteral("update"), true};
    spec.prestage = why;
    QString err;
    enqueue(spec, &err);
}

// Something held for a version this machine no longer wants (recalled, retargeted, skipped): let it go.
void AgentEngine::releaseUnwanted(const QString &product, const QSet<QString> &wanted)
{
    const QJsonObject p = pending(product);
    if (p.isEmpty() || wanted.contains(p.value(u"version").toString())) return;
    setPending(product, {});
    QtProduct r = qtState().product(product).value_or(QtProduct{});
    r.name = product;
    if (r.state == u"awaiting-approval" || r.state == u"ready") r.state = QStringLiteral("idle");
    qtState().upsertProduct(r);
    pruneCache(product);
    emit event(QStringLiteral("stateChanged"), status());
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
    const auto rec = qtState().product(product);
    const auto target = Version::parse(version);
    if (!target) { if (err) *err = QStringLiteral("'%1' is not a valid version").arg(version); return false; }
    if (const QString why = refusedByPolicy(product, *target); !why.isEmpty()) { if (err) *err = why; return false; }
    m_failedTarget.remove(product);   // an explicit request overrides the failure back-off
    qtState().setSetting(QStringLiteral("self.bad.") + product, QString());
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
        const auto rec = qtState().product(product);
        if (!rec || rec->previousVersion.isEmpty()) { if (err) *err = QStringLiteral("no previous version recorded for '%1'").arg(product); return false; }
        v = rec->previousVersion;
    }
    const auto target = Version::parse(v);
    if (!target) { if (err) *err = QStringLiteral("'%1' is not a valid version").arg(v); return false; }
    // An explicit target must be older; with none, "rollback" undoes the last change (after a downgrade that is newer).
    if (const auto rec = qtState().product(product); !version.isEmpty() && rec && !rec->installedVersion.isEmpty()) {
        if (const auto cur = Version::parse(rec->installedVersion); cur && !(*target < *cur)) {
            if (err) *err = QStringLiteral("%1 is not older than the installed %2: use install").arg(v, rec->installedVersion);
            return false;
        }
    }
    if (const QString why = refusedByPolicy(product, *target); !why.isEmpty()) { if (err) *err = why; return false; }
    if (const QString why = vendorRollbackRefusal(product); !why.isEmpty()) { if (err) *err = why; return false; }
    m_failedTarget.remove(product);
    qtState().setSetting(QStringLiteral("self.bad.") + product, QString());
    return enqueue({product, v, QStringLiteral("rollback"), false}, err);
}

// Manual installs and rollbacks may go anywhere except to a version the (signature-checked, stored) policy recalled.
QString AgentEngine::refusedByPolicy(const QString &product, const Version &v) const
{
    const auto policy = Policy::fromJson(QtBytes::view(qtState().currentPolicyJson()));
    if (!policy) return {};
    const ProductPolicy *pp = policy->product(product.toStdString());
    if (pp && pp->isRecalled(v.std())) return QStringLiteral("%1 %2 was recalled by the policy").arg(product, v.toString());
    return {};
}

QString AgentEngine::undoRefusal(const QString &product, const QString &from, const Version &to) const
{
    if (m_config.undoWindowHours <= 0) return QStringLiteral("undo without consent is turned off on this machine (undo_window_hours is 0)");
    const auto rec = qtState().product(product);
    const auto prev = rec ? Version::parse(rec->previousVersion) : std::nullopt;
    if (!rec || rec->installedVersion != from || !prev || *prev != to)
        return QStringLiteral("%1 is not the version installed before %2").arg(to.toString(), from);
    if (qtState().setting(QStringLiteral("undo.allowed.") + product).toString() != u"1")
        return QStringLiteral("the %1 release does not allow going back (published with --no-undo), or it is unknown whether it does").arg(from);
    const QDateTime at = qtState().lastInstalled(product, from);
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
    const auto rec = qtState().product(m_job->spec.product);
    m_job->from = rec ? rec->installedVersion : QString();
    m_job->target = *Version::parse(m_job->spec.version);
    m_job->id = qtState().createJob(m_job->spec.product, m_job->spec.kind, m_job->from, m_job->spec.version);
    m_job->clock.restart();
    m_job->clock.seedTotalSeconds(qtState().typicalJobSeconds(m_job->spec.product));
    log(QStringLiteral("info"), m_job->spec.product, QStringLiteral("%1 %2 -> %3 started%4").arg(m_job->spec.kind, m_job->from.isEmpty() ? QStringLiteral("(none)") : m_job->from, m_job->spec.version, m_job->spec.automatic ? QStringLiteral(" (policy)") : QStringLiteral(" (manual)")));
    QtProduct r = rec.value_or(QtProduct{});
    r.name = m_job->spec.product;
    r.state = QStringLiteral("updating");
    qtState().upsertProduct(r);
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
    qtState().updateJob(j.id, QStringLiteral("running"), phase, overall);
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
    progress(j, QStringLiteral("resolve"), 0, QStringLiteral("Looking up release %1").arg(j.spec.version));
    m_source->releaseByTag(pc->name, pc->repo, pc->tagPrefix + j.spec.version.toStdString(), [this, id = j.id](base::Result<Release> rel) {
        if (m_job && m_job->id == id) onRelease(*m_job, std::move(rel));
    });
}

// The release is found: fetch its manifest and the manifest's signature.
void AgentEngine::onRelease(Job &j, base::Result<Release> rel)
{
    if (!rel.ok()) { failJob(QStringLiteral("resolve"), q(rel.error().message)); return; }
    j.release = *rel;
    const ReleaseAsset *ma = j.release.asset("manifest.json");
    const ReleaseAsset *sa = j.release.asset("manifest.json.sig");
    if (!ma || !sa) { failJob(QStringLiteral("resolve"), QStringLiteral("release has no signed manifest")); return; }
    m_source->fetchAsset(*ma, [this, id = j.id, sa](base::Result<std::string> mb) {
        if (!m_job || m_job->id != id) return;
        if (!mb.ok()) { failJob(QStringLiteral("resolve"), q(mb.error().message)); return; }
        m_source->fetchAsset(*sa, [this, id, manifestBytes = QByteArray::fromStdString(*mb)](base::Result<std::string> sb) {
            if (!m_job || m_job->id != id) return;
            if (!sb.ok()) { failJob(QStringLiteral("resolve"), q(sb.error().message)); return; }
            acceptManifest(*m_job, manifestBytes, QByteArray::fromStdString(*sb));
        });
    });
}

// The signature is checked over the raw bytes before the manifest is parsed; then the manifest must describe this job.
void AgentEngine::acceptManifest(Job &j, const QByteArray &bytes, const QByteArray &sig)
{
    const QString bad = QtBytes::text(SignedDocument::verify(QtBytes::view(bytes), QtBytes::view(sig), m_config.publicKey));
    if (!bad.isEmpty()) { failJob(QStringLiteral("verify"), QStringLiteral("manifest signature: %1").arg(bad)); return; }
    std::string perr;
    const auto m = Manifest::fromJson(QtBytes::view(bytes), &perr);
    if (!m) { failJob(QStringLiteral("verify"), QStringLiteral("manifest invalid: %1").arg(q(perr))); return; }
    // The tag chooses the release, the signed manifest decides what it is: they must agree.
    if (q(m->product) != j.spec.product || Version(m->version) != j.target) {
        failJob(QStringLiteral("verify"), QStringLiteral("manifest describes %1 %2, expected %3 %4").arg(q(m->product), q(m->version.toString()), j.spec.product, j.spec.version));
        return;
    }
    if (m->minAgent && Version(*m->minAgent) > kAgentVersion) { failJob(QStringLiteral("verify"), QStringLiteral("requires agent %1 or newer").arg(q(m->minAgent->toString()))); return; }
    const Artifact *art = m->artifactFor(m_config.platform);
    if (!art) { failJob(QStringLiteral("verify"), QStringLiteral("no artifact for %1").arg(q(m_config.platform))); return; }
    if (const QString why = versionRefusal(j, *m); !why.isEmpty()) { failJob(QStringLiteral("verify"), why); return; }
    if (art->external()) {
        if (const QString refusal = externalRefusal(*art, j.spec.product); !refusal.isEmpty()) { failJob(QStringLiteral("verify"), refusal); return; }
    }
    if (art->url.empty() && !j.release.asset(art->asset)) { failJob(QStringLiteral("resolve"), QStringLiteral("release is missing asset %1").arg(q(art->asset))); return; }
    j.manifest = *m;
    j.artifact = *art;
    phaseDownload(j);
}

// Whether the release may replace the installed version: "" = yes.
QString AgentEngine::versionRefusal(const Job &j, const Manifest &m)
{
    if (j.from.isEmpty()) return {};
    const auto cur = Version::parse(j.from);
    if (!cur) return {};
    if (*cur < j.target && !m.upgradeFrom.contains(cur->std()))
        return QStringLiteral("%1 cannot be installed over %2 (upgrade_from %3)").arg(j.spec.version, j.from, q(m.upgradeFrom.toString()));
    // A manual downgrade needs the target release's consent. Downgrades the signed policy decided (recall -> previous,
    // pins) and the automatic rollback after a failed health check do not. One exception: undoing a recent update,
    // i.e. going back to the version installed just before (see undoRefusal for the exact conditions).
    if (!(j.target < *cur) || m.downgradeAllowed || j.spec.automatic) return {};
    const QString notUndo = undoRefusal(j.spec.product, j.from, j.target);
    if (!notUndo.isEmpty())
        return QStringLiteral("%1 does not allow manual downgrades (its release was not published with --allow-downgrade), and this is not an undo of a recent update: %2. To go back to it anyway, pin it in the policy (updraftctl policy pin)").arg(j.spec.version, notUndo);
    log(QStringLiteral("info"), j.spec.product, QStringLiteral("going back from %1 to %2: allowed as an undo of a recent update").arg(j.from, j.spec.version));
    return {};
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
        const ReleaseAsset *asset = d ? j.release.asset(d->asset) : nullptr;
        if (d && asset && d->size < j.artifact.size && QFileInfo::exists(cachePath(j.spec.product, j.from))) {
            j.deltaPath = j.pkgPath + QStringLiteral(".udelta");
            DownloadRequest dr;
            dr.request = m_source->downloadRequest(*asset);
            dr.destPath = j.deltaPath.toStdString();
            dr.expectedSize = d->size;
            dr.expectedSha256 = d->sha256;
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
        dr.request = m_source->downloadRequest(*j.release.asset(j.artifact.asset));
    } else {   // pinned to the vendor: a plain request, never the update source's credentials, and no hop off the allowed hosts
        dr.request.url = j.artifact.url;
        dr.request.setHeader("User-Agent", "updraft-agent");
        dr.request.timeoutMs = 30000;
        dr.allowedHosts = m_config.externalInstallers.hosts;
    }
    dr.destPath = j.pkgPath.toStdString();
    dr.expectedSize = j.artifact.size;
    dr.expectedSha256 = j.artifact.sha256;
    progress(j, QStringLiteral("download"), 0, QStringLiteral("Downloading %1").arg(j.artifact.url.empty() ? q(j.artifact.asset) : QUrl(q(j.artifact.url)).fileName()));
    j.downloadId = m_downloads.enqueue(dr);
}

void AgentEngine::phasePreflight(Job &j)
{
    j.phase = QStringLiteral("preflight");
    progress(j, QStringLiteral("preflight"), 0, QStringLiteral("Checking disk space"));
    const QStorageInfo si(q(m_config.stateDir));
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

QString AgentEngine::installMode(const QString &from, const Version &target)
{
    if (from.isEmpty()) return QStringLiteral("install");
    const auto cur = Version::parse(from);
    if (cur && target < *cur) return QStringLiteral("downgrade");
    return cur && *cur == target ? QStringLiteral("repair") : QStringLiteral("upgrade");
}

void AgentEngine::phaseInstall(Job &j)
{
    j.phase = QStringLiteral("install");
    progress(j, QStringLiteral("install"), 0, QStringLiteral("Installing %1 %2").arg(j.spec.product, j.spec.version));
    const ProductConfig *pc = productConfig(j.spec.product);
    const QString mode = installMode(j.from, j.target);
    if (j.artifact.external()) { phaseExternal(j); return; }
    if (pc->self) { handOffSelfUpdate(j, mode); return; }
    // everything the worker needs is copied: it never touches the engine except through postToJob
    InstallWork w{j.id, j.pkgPath, q(j.artifact.sha256), j.from, q(pc->installDir), dbPath(), q(m_config.stateDir), mode, m_config, &j.cancel};
    j.thread = std::thread([this, w] {
        const uds::RunResult r = runInstall(w);
        QMetaObject::invokeMethod(this, [this, id = w.id, r] { onInstallDone(id, r); }, Qt::QueuedConnection);
    });
}

// From the worker thread: run `f` on the engine's thread if job `id` is still the current one.
void AgentEngine::postToJob(int id, std::function<void(Job &)> f)
{
    QMetaObject::invokeMethod(this, [this, id, f = std::move(f)] { if (m_job && m_job->id == id) f(*m_job); }, Qt::QueuedConnection);
}

// Runs on the install worker. A database connection is not thread-safe: the worker opens its own.
uds::RunResult AgentEngine::runInstall(const InstallWork &w)
{
    uds::RunResult r;
    StateDb wdb;
    if (!wdb.open(w.dbFile.toStdString())) { r.error = "cannot open the state database: " + wdb.lastError(); return r; }
    uds::StateJournalSink sink(&wdb, w.id);
    setup::SetupOptions so;
    so.package = w.pkg.toStdString();
    so.trustedSha256 = w.sha.toStdString();   // from the signed manifest: stands in for a package signature
    so.instDir = w.instDir.toStdString();
    so.silent = true;
    so.systemOverride = w.cfg.system;
    so.allowForeignTarget = w.cfg.allowForeignTarget;
    setup::SetupSession session(so);
    // preparing the package (copy, hash, unpack) is the first 30% of the install phase, the script the rest
    session.setLoadProgress([this, id = w.id](double f, const std::string &stdStage) {
        const QString stage = QString::fromStdString(stdStage);
        postToJob(id, [this, f, stage](Job &j) { progress(j, QStringLiteral("install"), kPrepareShare * f, stage, {{"stage", stage}}); });
    });
    if (!session.load(&r.error)) return r;
    session.setJournal(&sink, uds::Journal::backupDirFor(w.stateDir.toStdString(), w.id));
    session.setMode(w.mode.toStdString(), w.from.toStdString());
    WorkerHost host;
    host.cancelFlag = w.cancel;
    host.onProgress = [this, id = w.id](int i, int n, const QString &d) {
        postToJob(id, [this, i, n, d](Job &j) {
            j.ops.op(i, n, d.toStdString());
            progress(j, QStringLiteral("install"), kPrepareShare + (1 - kPrepareShare) * j.ops.fraction(), d, {{"opIndex", i}, {"opCount", n}});
        });
    };
    host.onStep = [this, id = w.id](qint64 done, qint64 total, const QString &item) {
        postToJob(id, [this, done, total, item](Job &j) {
            j.ops.step(done, total, item.toStdString());
            progress(j, QStringLiteral("install"), kPrepareShare + (1 - kPrepareShare) * j.ops.fraction(), QString::fromStdString(j.ops.detail()),
                     {{"opIndex", j.ops.index()}, {"opCount", j.ops.count()}, {"item", item}, {"bytes", double(done)}, {"total", double(total)}});
        });
    };
    host.onDetail = [this, id = w.id](const QString &l) {
        postToJob(id, [this, id, l](Job &) { emit event(QStringLiteral("jobLog"), {{"job", id}, {"line", l}}); });
    };
    return session.install(&host);
}

// What was installed by a vendor installer, kept so a rollback knows how to remove it.
QJsonObject AgentEngine::vendorRecord(const QString &product) const
{
    return QJsonDocument::fromJson(qtState().setting(QStringLiteral("external.") + product).toByteArray()).object();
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
    if (!Has::item(ext.products, product.toStdString())) return QStringLiteral("%1 may not use a vendor installer on this machine (add it to external_installers.products)").arg(product);
    if (productConfig(product)->self) return QStringLiteral("the updater cannot update itself with a vendor installer");
    if (art.installer->license && !Has::item(ext.licenses, art.installer->license->name) && !m_acceptedLicenses.value(product).contains(q(art.installer->license->name)))
        return QStringLiteral("%1 needs the licence \"%2\" (%3), which is not in external_installers.licenses").arg(product, q(art.installer->license->name), q(art.installer->license->textUrl));
    if (art.url.empty()) return {};
    const QString host = QUrl(q(art.url)).host().toLower();
    if (!Has::item(ext.hosts, host.toStdString())) return QStringLiteral("%1 downloads from %2, which is not in external_installers.hosts").arg(product, host);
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
    const std::string file = j.pkgPath.toStdString(), sha = j.artifact.sha256, os = m_config.platform.substr(0, m_config.platform.find('-'));
    const qint64 size = j.artifact.size;
    std::atomic<bool> *cancelFlag = &j.cancel;
    const QJsonObject old = j.spec.kind == u"rollback" ? vendorRecord(j.spec.product) : QJsonObject();   // what to remove before going back
    j.thread = std::thread([this, id, spec, file, sha, size, os, cancelFlag, old] {
        ExternalInstaller::Host host;
        host.cancel = cancelFlag;
        host.line = [this, id](const std::string &line) {
            QMetaObject::invokeMethod(this, [this, id, l = q(line)] { if (m_job && m_job->id == id) emit event(QStringLiteral("jobLog"), {{"job", id}, {"line", l}}); }, Qt::QueuedConnection);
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
        if (er.ok && !ExternalInstaller::uninstallUsesFile(spec)) QFile::remove(q(file));
        QMetaObject::invokeMethod(this, [this, id, r, er] {
            if (er.uninstalled) forgetVendorInstall(m_job ? m_job->spec.product : QString());
            if (er.rebootRequired && m_job && m_job->id == id) log(QStringLiteral("warn"), m_job->spec.product, QStringLiteral("the installer asks for a restart (exit code %1)").arg(er.exitCode));
            onInstallDone(id, r);
        }, Qt::QueuedConnection);
    });
}

// Runs the uninstall recorded when `old` was installed (the signed manifest of that release, checked again by the parser).
ExternalResult AgentEngine::removeVendorInstall(const QJsonObject &old, const std::string &os, const ExternalInstaller::Host &host)
{
    ExternalResult res;
    std::string why;
    const auto spec = InstallerSpec::fromJson(QtJson::fromQt(old.value(u"installer")), &why);
    if (!spec) { res.error = "the recorded installer description is invalid: " + why; return res; }
    res = ExternalInstaller::uninstall(*spec, old.value(u"file").toString().toStdString(), old.value(u"sha256").toString().toStdString(), qint64(old.value(u"size").toDouble()), os, host);
    if (!res.ok) res.error = "could not uninstall " + old.value(u"version").toString().toStdString() + ": " + res.error;
    else if (const QString f = old.value(u"file").toString(); !f.isEmpty()) QFile::remove(f);
    return res;
}

// The vendor install is gone: nothing is installed until the older one succeeds.
void AgentEngine::forgetVendorInstall(const QString &product)
{
    if (product.isEmpty()) return;
    qtState().setSetting(QStringLiteral("external.") + product, QString());
    qtState().setSetting(QStringLiteral("delivery.") + product, QString());
    QtProduct rec = qtState().product(product).value_or(QtProduct{});
    rec.name = product;
    rec.installedVersion.clear();
    qtState().upsertProduct(rec);
    log(QStringLiteral("info"), product, QStringLiteral("the installed version was removed by its uninstaller"));
}

void AgentEngine::onInstallDone(int jobId, const uds::RunResult &r)
{
    if (!m_job || m_job->id != jobId) return;
    Job &j = *m_job;
    j.joinWorker();
    if (!r.ok) {
        const QString state = r.rolledBack || r.cancelled ? QStringLiteral("rolledback") : QStringLiteral("failed");
        finishJob(false, state, r.cancelled ? QStringLiteral("cancelled") : QString::fromStdString(r.error) + (r.rolledBack ? QStringLiteral(" (changes rolled back)") : QString()));
        return;
    }
    const InstallLog oldLog = j.from.isEmpty() ? InstallLog() : qtState().installLog(j.spec.product, j.from);
    qtState().replaceInstallLog(j.spec.product, j.spec.version, r.installLog);
    if (!j.from.isEmpty() && j.from != j.spec.version && !j.artifact.external()) {   // a vendor installer keeps no log of its files here
        cleanupStaleFiles(j.spec.product, oldLog, r.installLog);
        qtState().clearInstallLog(j.spec.product, j.from);
    }
    QtProduct rec = qtState().product(j.spec.product).value_or(QtProduct{});
    rec.name = j.spec.product;
    rec.previousVersion = j.from != j.spec.version ? j.from : rec.previousVersion;
    rec.installedVersion = j.spec.version;
    rec.state = QStringLiteral("idle");
    qtState().upsertProduct(rec);
    // Whether this version may later be undone without consent comes from its own signed manifest; unknown = no.
    const bool undo = q(j.manifest.product) == j.spec.product && Version(j.manifest.version) == j.target && j.manifest.undoAllowed && (!j.artifact.external() || j.artifact.installer->uninstall);   // a vendor install can be undone only if its manifest says how to remove it
    qtState().setSetting(QStringLiteral("undo.allowed.") + j.spec.product, undo ? QStringLiteral("1") : QStringLiteral("0"));
    qtState().setSetting(QStringLiteral("delivery.") + j.spec.product, j.artifact.external() ? QStringLiteral("vendor") : QString());
    qtState().setSetting(QStringLiteral("external.") + j.spec.product, j.artifact.external()
        ? QString::fromUtf8(QJsonDocument(QJsonObject{{"version", j.spec.version}, {"installer", QtJson::toQt(j.artifact.installer->toJson())}, {"sha256", q(j.artifact.sha256)}, {"size", double(j.artifact.size)}, {"file", j.pkgPath}}).toJson(QJsonDocument::Compact))
        : QString());
    for (const std::string &w : r.warnings) log(QStringLiteral("warn"), j.spec.product, QString::fromStdString(w));
    phaseHealthCheck(j);
}

void AgentEngine::cleanupStaleFiles(const QString &product, const InstallLog &oldLog, const InstallLog &newLog)
{
    std::set<std::pair<std::string, std::string>> keep;
    for (const InstallLogEntry &e : newLog) keep.insert({e.kind, e.target});
    std::vector<std::string> dirs;
    int removed = 0;
    for (const InstallLogEntry &e : oldLog) {
        if (keep.contains({e.kind, e.target})) continue;
        if (e.kind == "file" || e.kind == "symlink" || e.kind == "pending_delete") { if (uds::Files::removeFileOrLink(e.target)) ++removed; }
        else if (e.kind == "dir") dirs.push_back(e.target);
    }
    std::sort(dirs.begin(), dirs.end(), [](const std::string &a, const std::string &b) { return a.size() > b.size(); });
    for (const std::string &d : dirs) {   // only empty folders go
        std::error_code ec;
        if (std::filesystem::is_directory(std::filesystem::symlink_status(base::Fs::path(d), ec))) std::filesystem::remove(base::Fs::path(d), ec);
    }
    if (removed) log(QStringLiteral("info"), product, QStringLiteral("removed %1 file(s) the new version no longer ships").arg(removed));
}

void AgentEngine::phaseHealthCheck(Job &j)
{
    const ProductConfig *pc = productConfig(j.spec.product);
    // Rollbacks are the escape hatch: they are never health-gated (that could flap between two versions).
    if (pc->healthCheck.empty() || j.spec.kind == u"rollback") { finishJob(true, QStringLiteral("succeeded"), {}); return; }
    j.phase = QStringLiteral("health");
    progress(j, QStringLiteral("health"), 0, QStringLiteral("Running health check"));
    const int id = j.id;
    const std::vector<std::string> cmd = pc->healthCheck;
    const int timeoutMs = pc->healthCheckTimeoutMs;
    // The install worker is done (joined in onInstallDone): the health check gets the job's thread.
    j.joinWorker();
    j.thread = std::thread([this, id, cmd, timeoutMs, stop = &j.stopHealth] {
        base::Process::Options o;
        o.timeoutMs = timeoutMs;
        o.discardOutput = true;
        o.cancelled = [stop] { return stop->load(); };
        const auto r = base::Process::run(cmd.front(), std::vector<std::string>(cmd.begin() + 1, cmd.end()), o);
        if (r.cancelled) return;   // the engine is going away
        const QString why = !r.started ? QStringLiteral("could not start")
                          : r.timedOut ? QStringLiteral("did not finish in %1 s").arg(timeoutMs / 1000)
                          : r.crashed ? QStringLiteral("crashed")
                          : QStringLiteral("exit %1").arg(r.exitCode);
        const bool ok = r.ok();
        postToJob(id, [this, ok, why](Job &jj) { onHealthDone(jj, ok, why); });
    });
}

void AgentEngine::onHealthDone(Job &j, bool ok, const QString &why)
{
    if (ok) { finishJob(true, QStringLiteral("succeeded"), {}); return; }
    const QString from = j.from, product = j.spec.product;
    finishJob(false, QStringLiteral("failed"), QStringLiteral("health check failed (%1)").arg(why));
    // Automatic rollback to the previous version, from the package cache when possible.
    if (!from.isEmpty()) {
        log(QStringLiteral("warn"), product, QStringLiteral("rolling back to %1 after a failed health check").arg(from));
        QString err;
        m_failedTarget.remove(product);
        enqueue({product, from, QStringLiteral("rollback"), true}, &err);
    }
}

void AgentEngine::finishJob(bool ok, const QString &state, const QString &error)
{
    if (!m_job) return;
    Job &j = *m_job;
    qtState().updateJob(j.id, state, ok ? QStringLiteral("done") : j.phase, ok ? 1.0 : 0.0, error);
    if (ok) {
        // what was waiting for approval is settled once that version (or a newer one) is installed
        const QJsonObject p = pending(j.spec.product);
        const auto waiting = Version::parse(p.value(u"version").toString());
        if (!p.isEmpty() && (!waiting || !(j.target < *waiting))) setPending(j.spec.product, {});
        m_db.clearJournal(j.id);
        QDir(QtText::fromStd(uds::Journal::backupDirFor(m_config.stateDir, j.id))).removeRecursively();
        pruneCache(j.spec.product);
    } else {
        QtProduct rec = qtState().product(j.spec.product).value_or(QtProduct{});
        rec.name = j.spec.product;
        rec.state = QStringLiteral("idle");
        qtState().upsertProduct(rec);
        if (j.spec.automatic) m_failedTarget.insert(j.spec.product, j.spec.version);
    }
    const double seconds = j.clock.elapsedMs() / 1000.0;
    queueReport(j, state, error);
    log(ok ? QStringLiteral("info") : QStringLiteral("error"), j.spec.product,
        ok ? QStringLiteral("%1 to %2 succeeded in %3").arg(j.spec.kind, j.spec.version, formatDuration(seconds))
           : QStringLiteral("%1 to %2 %3 after %4: %5").arg(j.spec.kind, j.spec.version, state, formatDuration(seconds), error));
    emit event(QStringLiteral("jobFinished"), {{"job", j.id}, {"product", j.spec.product}, {"kind", j.spec.kind}, {"version", j.spec.version}, {"ok", ok}, {"state", state}, {"error", error}, {"seconds", seconds}});
    j.joinWorker();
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
    if (m_config.report.url.empty()) return;
    const QString code = QString::fromStdString(ReportFacts::errorCode(error.toStdString()));
    const auto rec = qtState().product(j.spec.product);
    const ProductConfig *pc = productConfig(j.spec.product);
    QJsonObject r{{"machine", machineHash()}, {"platform", q(m_config.platform)}, {"agent", kAgentVersion.toString()},
                  {"product", j.spec.product}, {"from", j.from}, {"version", j.spec.version},
                  {"channel", rec && !rec->channel.isEmpty() ? rec->channel : (pc ? q(pc->channel) : QString())},
                  {"kind", j.spec.kind}, {"automatic", j.spec.automatic}, {"outcome", outcome}, {"rollback", j.spec.kind == u"rollback" || outcome == u"rolledback"},
                  {"ts", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
    if (!code.isEmpty()) r["error_code"] = code;
    queueRecord(r);
}

// A snapshot of this machine, not an event: per product what is installed and what is downloaded and waiting (and until
// when). It is only sent when it differs from the last one, or after a day. Same privacy rules as job reports; the host
// groups are the admin's own labels for rings and are what lets a fleet view roll machines up.
QString AgentEngine::machineHash() const
{
    return QString::fromStdString(ReportFacts::machineHash(m_config.publicKey, m_config.machineId));
}

void AgentEngine::maybeQueueTelemetry()
{
    if (m_config.report.url.empty() || !m_config.report.telemetry) return;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QDateTime last = QDateTime::fromString(qtState().setting(QStringLiteral("telemetry.report.ts")).toString(), Qt::ISODate);
    const int everyMinutes = std::min(60, std::max(1, m_config.checkIntervalMinutes));
    if (last.isValid() && last.secsTo(now) < everyMinutes * 60) return;
    TelemetryCollector::Inputs in;
    in.uptimeSeconds = m_startedAt.secsTo(now);
    in.queuedReports = m_db.pendingReportCount();
    in.machineHash = machineHash().toStdString();
    in.agentVersion = kAgentVersion.toString().toStdString();
    QJsonObject r = QtJson::toQt(TelemetryCollector::collect(m_config, in)).toObject();
    r["ts"] = now.toString(Qt::ISODate);
    qtState().setSetting(QStringLiteral("telemetry.report.ts"), now.toString(Qt::ISODate));
    queueRecord(r);
}

void AgentEngine::maybeQueueState()
{
    maybeQueueTelemetry();
    if (m_config.report.url.empty() || !m_config.report.state) return;
    QJsonArray products;
    for (const ProductConfig &pc : m_config.products) {
        const QString name = q(pc.name);
        const auto rec = qtState().product(name);
        QJsonObject o{{"product", name}, {"installed", rec ? rec->installedVersion : QString()},
                      {"channel", rec && !rec->channel.isEmpty() ? rec->channel : q(pc.channel)}, {"install_mode", installModeFor(name)}};
        if (qtState().setting(QStringLiteral("delivery.") + name).toString() == u"vendor") o["delivery"] = QStringLiteral("vendor");   // installed by the vendor's own installer
        if (const QJsonObject p = pending(name); !p.isEmpty()) {
            o["ready"] = p.value(u"version").toString();
            o["ready_reason"] = p.value(u"reason").toString(QStringLiteral("approval"));
            if (p.contains(u"installAt")) o["install_at"] = p.value(u"installAt").toString();
        }
        products.append(o);
    }
    QJsonArray groups;
    for (const std::string &g : m_config.hostGroups) groups.append(q(g));
    QJsonObject r{{"type", "state"}, {"machine", machineHash()}, {"platform", q(m_config.platform)}, {"agent", kAgentVersion.toString()}, {"products", products}};
    if (!groups.isEmpty()) r["host_groups"] = groups;
    const QByteArray sig = QCryptographicHash::hash(QJsonDocument(r).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex();
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QDateTime last = QDateTime::fromString(qtState().setting(QStringLiteral("state.report.ts")).toString(), Qt::ISODate);
    if (sig == qtState().setting(QStringLiteral("state.report.sig")).toByteArray() && last.isValid() && last.secsTo(now) < 24 * 3600) return;
    r["ts"] = now.toString(Qt::ISODate);
    qtState().setSetting(QStringLiteral("state.report.sig"), QString::fromLatin1(sig));
    qtState().setSetting(QStringLiteral("state.report.ts"), now.toString(Qt::ISODate));
    queueRecord(r);
}

void AgentEngine::queueCommandResult(const QString &commandId, const QString &outcome, const QString &code)
{
    QJsonObject r{{"type", "command_result"}, {"machine", machineHash()}, {"command", commandId}, {"outcome", outcome}, {"code", code}};
    m_outbox->queue(QJsonDocument(r).toJson(QJsonDocument::Compact).toStdString());
}

void AgentEngine::handleCommands(const QJsonArray &envelopes)
{
    for (const QJsonValue &e : envelopes) {
        const QByteArray bytes = QJsonDocument(e.toObject()).toJson(QJsonDocument::Compact);
        const fleet::CommandContext ctx{machineHash().toStdString(), m_config.hostGroups, base::Time::now(),
                                        qtState().setting(QStringLiteral("command.serial")).toLongLong()};
        const auto v = fleet::CommandVerifier::verify(QtBytes::view(bytes), m_config.publicKey, ctx);
        if (v.notForThisMachine) continue;
        if (!v.command) { log(QStringLiteral("warn"), {}, QStringLiteral("ignored a command: %1").arg(QString::fromStdString(v.error))); continue; }
        // The serial is recorded before the command runs, so a crash in the middle can never replay it.
        qtState().setSetting(QStringLiteral("command.serial"), QString::number(v.command->serial));
        EngineCommands target(*this);
        const auto result = CommandExecutor(target).run(*v.command);
        const QString id = QString::fromStdString(v.command->id);
        log(QStringLiteral("info"), QString::fromStdString(v.command->product),
            QStringLiteral("command %1 (%2): %3").arg(id, QString::fromStdString(fleet::CommandCodec::actionName(v.command->action)), q(result.outcome)));
        queueCommandResult(id, q(result.outcome), q(result.code));
        QMetaObject::invokeMethod(this, &AgentEngine::flushReports, Qt::QueuedConnection);
    }
}

// The outbox keeps its records in the state db; commands in the server's answer go through handleCommands.
std::unique_ptr<ReportOutbox> AgentEngine::makeOutbox(QNetworkAccessManager *nam)
{
    ReportOutbox::Hooks hooks;
    hooks.commandFields = [this] {
        base::Json::Object o;
        o["machine"] = machineHash().toStdString();
        base::Json groups = base::Json::Array{};
        for (const std::string &g : m_config.hostGroups) groups.push(g);
        o["host_groups"] = std::move(groups);
        o["after"] = qtState().setting(QStringLiteral("command.serial")).toLongLong();
        return o;
    };
    hooks.onCommands = [this](const base::Json &commands) {
        if (commands.isArray()) handleCommands(QJsonDocument::fromJson(QByteArray::fromStdString(commands.dump())).array());
    };
    hooks.warn = [this](const std::string &m) { log(QStringLiteral("warn"), {}, QString::fromStdString(m)); };
    ReportOutbox::Settings s{m_config.report.url, m_config.report.token,
                             m_config.github.userAgent, m_config.report.commands};
    if (m_config.report.url.empty()) s.url.clear();
    return std::make_unique<ReportOutbox>(std::make_unique<StateDbReportStore>(m_db), std::make_unique<io::QtHttpClient>(nam),
                                          std::move(s), std::move(hooks));
}

void AgentEngine::queueRecord(const QJsonObject &r)
{
    m_outbox->queue(QJsonDocument(r).toJson(QJsonDocument::Compact).toStdString());
    QMetaObject::invokeMethod(this, &AgentEngine::flushReports, Qt::QueuedConnection);
}

void AgentEngine::flushReports() { m_outbox->flush(); }

// ---------------------------------------------------------------- ask before installing

QString AgentEngine::installModeFor(const QString &product) const
{
    const ProductConfig *pc = productConfig(product);
    return q(pc && !pc->installMode.empty() ? pc->installMode : m_config.installMode);
}

QJsonObject AgentEngine::pending(const QString &product) const
{
    return QJsonDocument::fromJson(qtState().setting(QStringLiteral("pending.") + product).toByteArray()).object();
}

void AgentEngine::setPending(const QString &product, const QJsonObject &p)
{
    qtState().setSetting(QStringLiteral("pending.") + product, p.isEmpty() ? QByteArray() : QJsonDocument(p).toJson(QJsonDocument::Compact));
}

// The package is downloaded and verified: keep it, remember the release (with its notes) and wait (for the user, a
// maintenance window, a scheduled time, or the rollout reaching this machine).
void AgentEngine::holdReady(Job &j, const QString &reason, const QDateTime &until)
{
    const QJsonObject old = pending(j.spec.product);
    const auto merge = HoldRule::merge(old.value(u"version").toString().toStdString(), old.value(u"reason").toString().toStdString(),
                                       j.spec.version.toStdString(), reason.toStdString());
    const bool ahead = HoldRule::fetchedAhead(reason.toStdString());
    const bool approval = reason == u"approval";
    const QString state = approval ? QStringLiteral("awaiting-approval") : QStringLiteral("ready");
    const QJsonObject p = holdRecord(j, reason, until, old, merge);
    if (!merge.keepOld) setPending(j.spec.product, p);
    qtState().updateJob(j.id, state, approval ? QStringLiteral("approval") : QStringLiteral("ready"), 0.6, {});
    if (!merge.keepOld) {
        QtProduct rec = qtState().product(j.spec.product).value_or(QtProduct{});
        rec.name = j.spec.product;
        rec.state = ahead ? rec.state : state;   // a package fetched ahead of time is not an update for this machine yet
        qtState().upsertProduct(rec);
    }
    log(QStringLiteral("info"), j.spec.product, holdMessage(j.spec.version, reason, until));
    QJsonObject ev = p;
    ev["product"] = j.spec.product;
    if (approval) {
        queueReport(j, QStringLiteral("awaiting-approval"), {});
        ev["notify"] = p.value(u"mode").toString() == u"ask";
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

// The record kept for a held release (the "pending.<product>" setting): what it is, since when and why it waits.
QJsonObject AgentEngine::holdRecord(const Job &j, const QString &reason, const QDateTime &until, const QJsonObject &old, const HoldRule::Merge &merge) const
{
    const QString since = merge.keepSince && old.contains(u"since") ? old.value(u"since").toString() : m_now().toString(Qt::ISODate);
    QJsonObject p{{"version", j.spec.version}, {"from", j.from}, {"since", since}, {"mode", installModeFor(j.spec.product)}, {"reason", reason},
                  {"notes", q(j.manifest.notesMarkdown).left(64 * 1024)}};
    if (j.manifest.released) p["released"] = q(base::Time::toIso(*j.manifest.released, false));
    if (reason == u"attended")
        p["external"] = QJsonObject{{"installer", QtJson::toQt(j.artifact.installer->toJson())}, {"sha256", q(j.artifact.sha256)}, {"size", double(j.artifact.size)}, {"url", q(j.artifact.url)}};
    if (until.isValid()) p["installAt"] = until.toString(Qt::ISODate);
    if (merge.keepApproval)
        for (const char *k : {"approved", "when"})
            if (old.contains(QLatin1String(k))) p[QLatin1String(k)] = old.value(QLatin1String(k));
    if (j.spec.forceAfterHours >= 0 && !HoldRule::fetchedAhead(reason.toStdString())) {
        QDateTime base = QDateTime::fromString(since, Qt::ISODate);
        if (const auto &fl = m_targetInfo.value(j.spec.product).floor; fl && QtTime::fromStd(*fl) > base) base = QtTime::fromStd(*fl);
        p["forceAt"] = base.addSecs(qint64(j.spec.forceAfterHours) * 3600).toString(Qt::ISODate);
    }
    return p;
}

QString AgentEngine::holdMessage(const QString &version, const QString &reason, const QDateTime &until)
{
    if (reason == u"attended") return QStringLiteral("%1 is downloaded and verified; its installer needs you: start it from the agent window").arg(version);
    if (reason == u"approval") return QStringLiteral("%1 is downloaded and verified; waiting for approval to install it").arg(version);
    if (HoldRule::fetchedAhead(reason.toStdString()))
        return QStringLiteral("%1 is downloaded and verified ahead of time (%2); it installs when it becomes this machine's target")
            .arg(version, reason == u"next" ? QStringLiteral("announced") : QStringLiteral("rollout not reached yet"));
    const QString when = until.isValid() ? QStringLiteral(" until %1").arg(until.toString(QStringLiteral("yyyy-MM-dd HH:mm"))) : QString();
    return QStringLiteral("%1 is downloaded and verified; installing waits for %2%3")
        .arg(version, reason == u"window" ? QStringLiteral("the maintenance window") : QStringLiteral("its scheduled time"), when);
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
    const ExternalResult r = ExternalInstaller::launch(*spec, file.toStdString(), art.sha256, art.size, m_config.platform.substr(0, m_config.platform.find('-')));
    if (!r.ok) return fail(q(r.error));
    QJsonObject np = p;
    np["launchedAt"] = m_now().toString(Qt::ISODate);
    setPending(product, np);
    log(QStringLiteral("info"), product, QStringLiteral("started the %1 installer; Updraft cannot see how it ends").arg(v->toString()));
    return true;
}

bool AgentEngine::approve(const QString &product, const QString &version, const QString &when, QString *err)
{
    const auto fail = [err](const QString &m) { if (err) *err = m; return false; };
    QJsonObject p = pending(product);
    if (p.isEmpty()) return fail(QStringLiteral("nothing of %1 is waiting for approval").arg(product));
    const QString v = version.isEmpty() ? p.value(u"version").toString() : version;
    if (p.value(u"version").toString() != v) return fail(QStringLiteral("%1 %2 is not waiting for approval (%3 is)").arg(product, v, p.value(u"version").toString()));
    if (HoldRule::fetchedAhead(p.value(u"reason").toString().toStdString()))
        return fail(QStringLiteral("%1 %2 is downloaded ahead of time and is not this machine's update yet; to install it anyway use: agent install %1 %2").arg(product, v));
    if (when == u"now" || when.isEmpty()) return approveNow(product, v, p, err);
    if (when == u"window") return approveForWindow(product, v, p, err);
    // a time the user picked: install then, but never before the publisher's own date
    if (const auto at = QtTime::fromStd(InstallSchedule::parseTime(when.toStdString()))) return approveAt(product, v, p, *at, err);
    return fail(QStringLiteral("when must be \"now\", \"window\" or a date and time like 2026-12-20T02:00"));
}

bool AgentEngine::approveNow(const QString &product, const QString &v, QJsonObject p, QString *err)
{
    const QDateTime now = m_now();
    if (const QDateTime fl = publisherNext(product, now); fl > now)
        log(QStringLiteral("info"), product, QStringLiteral("installing %1 now although the publisher scheduled it for %2 (a manual install)").arg(v, fl.toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
    if (!install(product, v, err)) return false;   // a manual job: runs at once, outside any maintenance window
    p["approved"] = true;
    p["when"] = QStringLiteral("now");
    setPending(product, p);
    log(QStringLiteral("info"), product, QStringLiteral("%1 approved: installing now").arg(v));
    return true;
}

bool AgentEngine::approveForWindow(const QString &product, const QString &v, QJsonObject p, QString *err)
{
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

bool AgentEngine::approveAt(const QString &product, const QString &v, QJsonObject p, const QDateTime &at, QString *err)
{
    const QDateTime now = m_now();
    if (at > now.addYears(1)) { if (err) *err = QStringLiteral("that is more than a year away"); return false; }
    p["approved"] = true;
    p["when"] = at.toString(Qt::ISODate);
    setPending(product, p);
    const QDateTime floor = publisherNext(product, now);
    log(QStringLiteral("info"), product, QStringLiteral("%1 approved: installing at %2%3").arg(v, at.toString(QStringLiteral("yyyy-MM-dd HH:mm")),
        floor > at ? QStringLiteral(" (not before %1, the publisher's date)").arg(floor.toString(QStringLiteral("yyyy-MM-dd HH:mm"))) : QString()));
    reevaluate();
    emit event(QStringLiteral("stateChanged"), status());
    return true;
}

bool AgentEngine::skip(const QString &product, const QString &version, QString *err)
{
    if (!productConfig(product)) { if (err) *err = QStringLiteral("unknown product '%1'").arg(product); return false; }
    const QJsonObject p = pending(product);
    const QString v = version.isEmpty() ? p.value(u"version").toString() : version;
    if (!Version::parse(v)) { if (err) *err = QStringLiteral("which version? nothing is waiting for approval"); return false; }
    qtState().setSetting(QStringLiteral("skip.") + product, v);
    if (p.value(u"version").toString() == v) {
        setPending(product, {});
        QtProduct rec = qtState().product(product).value_or(QtProduct{});
        rec.name = product;
        if (rec.state == u"awaiting-approval") rec.state = QStringLiteral("idle");
        qtState().upsertProduct(rec);
    }
    log(QStringLiteral("info"), product, QStringLiteral("version %1 skipped; a newer version will be offered again").arg(v));
    pruneCache(product);
    emit event(QStringLiteral("stateChanged"), status());
    return true;
}

void AgentEngine::pruneCache(const QString &product)
{
    const auto rec = qtState().product(product);
    std::vector<std::string> keep{pending(product).value(u"version").toString().toStdString()};
    if (rec) keep.insert(keep.end(), {rec->installedVersion.toStdString(), rec->previousVersion.toStdString()});
    packageCache().prune(product.toStdString(), keep, m_config.keepPackages);
}

// ---------------------------------------------------------------- introspection

QJsonArray AgentEngine::products() const
{
    QJsonArray a;
    for (const ProductConfig &pc : m_config.products) {
        const QString name = q(pc.name);
        const auto rec = qtState().product(name);
        QJsonObject o{{"name", name}, {"channel", rec && !rec->channel.isEmpty() ? rec->channel : q(pc.channel)},
                      {"installed", rec ? rec->installedVersion : QString()}, {"previous", rec ? rec->previousVersion : QString()},
                      {"state", rec ? rec->state : QStringLiteral("idle")}};
        if (m_lastResolution.contains(name)) {
            const Resolution &r = m_lastResolution[name];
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
        o["installMode"] = installModeFor(name);
        if (const QJsonObject p = pending(name); !p.isEmpty()) o["pending"] = p;
        if (const QString s = qtState().setting(QStringLiteral("skip.") + name).toString(); !s.isEmpty()) o["skipped"] = s;
        a.append(o);
    }
    return a;
}

QJsonObject AgentEngine::status() const
{
    QJsonObject o{{"paused", m_paused}, {"checking", m_checking}, {"queued", int(m_queue.size())},
                  {"state", m_job ? QStringLiteral("working") : (m_checking ? QStringLiteral("checking") : QStringLiteral("idle"))},
                  {"machineId", q(m_config.machineId)}, {"platform", q(m_config.platform)}};
    if (const auto serial = m_db.currentPolicySerial()) o["policySerial"] = double(*serial);
    if (m_lastCheck.isValid()) o["lastCheck"] = m_lastCheck.toString(Qt::ISODate);
    if (!m_lastCheckError.isEmpty()) o["lastCheckError"] = m_lastCheckError;
    if (const QString d = deferralReason(); !d.isEmpty()) o["deferred"] = d;
    o["maintenanceWindow"] = m_config.maintenanceWindow.enabled;
    o["source"] = q(m_source->describe());   // never the credentials
    if (!m_config.report.url.empty()) o["reportsQueued"] = m_db.pendingReportCount();
    if (m_job) o["job"] = QJsonObject{{"id", m_job->id}, {"product", m_job->spec.product}, {"kind", m_job->spec.kind}, {"version", m_job->spec.version}, {"phase", m_job->phase}};
    return o;
}

QJsonArray AgentEngine::history(int limit) const
{
    QJsonArray a;
    for (const EventRecord &e : m_db.recentEvents(limit))
        a.append(QJsonObject{{"ts", e.ts ? QtText::fromStd(base::Time::toIso(*e.ts)) : QString()}, {"level", QtText::fromStd(e.level)},
                              {"product", QtText::fromStd(e.product)}, {"message", QtText::fromStd(e.message)}});
    return a;
}

QJsonArray AgentEngine::jobs(int limit) const
{
    QJsonArray a;
    for (const QtJob &j : qtState().recentJobs(limit)) {
        QJsonObject o{{"job", j.id}, {"product", j.product}, {"kind", j.kind}, {"from", j.fromVer}, {"version", j.toVer},
                      {"state", j.state}, {"phase", j.phase}, {"progress", j.progress}, {"error", j.error},
                      {"started", j.started.toString(Qt::ISODateWithMs)}, {"seconds", j.seconds}};
        if (j.finished.isValid()) o["finished"] = j.finished.toString(Qt::ISODateWithMs);
        a.append(o);
    }
    return a;
}

} // namespace updraft::agent
