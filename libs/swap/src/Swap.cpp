#include "updraft/swap/Swap.h"
#include "updraft/core/TrustedPath.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/uds/FsUtil.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QThread>

#ifdef Q_OS_WIN
#include <QtCore/qt_windows.h>
#else
#include <cerrno>
#include <csignal>
#endif

namespace updraft::swap {

namespace {
const char *const kPhases[] = {"planned", "waiting", "installing", "starting", "committed", "rollingBack", "rolledBack", "failed"};

QStringList strings(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray()) out << x.toString();
    return out;
}

bool writeJsonDurable(const QString &path, const QJsonObject &o, QString *err)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { if (err) *err = f.errorString(); return false; }
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    if (!f.commit()) { if (err) *err = f.errorString(); return false; }
    return uds::fsu::syncFile(path, err);
}

std::optional<QJsonObject> readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return std::nullopt;
    QJsonParseError pe;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !d.isObject()) return std::nullopt;
    return d.object();
}
} // namespace

QString phaseName(Phase p) { return QString::fromLatin1(kPhases[int(p)]); }
std::optional<Phase> parsePhase(const QString &s)
{
    for (int i = 0; i < int(std::size(kPhases)); ++i) if (s == QLatin1String(kPhases[i])) return Phase(i);
    return std::nullopt;
}
bool isTerminal(Phase p) { return p == Phase::Committed || p == Phase::RolledBack || p == Phase::Failed; }

QJsonObject systemToJson(const uds::SystemContext &s)
{
    return {{"home", s.home}, {"temp", s.temp}, {"programFiles", s.programFiles}, {"programFiles64", s.programFiles64},
            {"appData", s.appData}, {"localAppData", s.localAppData}, {"desktop", s.desktop},
            {"startMenuPrograms", s.startMenuPrograms}, {"commonStartMenuPrograms", s.commonStartMenuPrograms},
            {"programData", s.programData}, {"sysRoot", s.sysRoot}};
}

uds::SystemContext systemFromJson(const QJsonObject &o)
{
    uds::SystemContext s;
    s.home = o.value("home").toString(); s.temp = o.value("temp").toString();
    s.programFiles = o.value("programFiles").toString(); s.programFiles64 = o.value("programFiles64").toString();
    s.appData = o.value("appData").toString(); s.localAppData = o.value("localAppData").toString();
    s.desktop = o.value("desktop").toString(); s.startMenuPrograms = o.value("startMenuPrograms").toString();
    s.commonStartMenuPrograms = o.value("commonStartMenuPrograms").toString(); s.programData = o.value("programData").toString();
    s.sysRoot = o.value("sysRoot").toString();
    return s;
}

QJsonArray installLogToJson(const QList<InstallLogEntry> &log)
{
    QJsonArray a;
    for (const InstallLogEntry &e : log) a.append(logEntryToJson(e));
    return a;
}

QList<InstallLogEntry> installLogFromJson(const QJsonArray &a)
{
    QList<InstallLogEntry> out;
    for (const QJsonValue &v : a) {
        const QJsonObject o = v.toObject();
        out << logEntryFromJson(o);
    }
    return out;
}

QJsonObject SwapPlan::toJson() const
{
    QJsonObject o{{"product", product}, {"package", package}, {"instDir", instDir}, {"from", from}, {"to", to}, {"mode", mode},
                  {"agentPid", agentPid}, {"restartCommand", QJsonArray::fromStringList(restartCommand)},
                  {"stopCommand", QJsonArray::fromStringList(stopCommand)}, {"waitExitMs", waitExitMs},
                  {"confirmTimeoutMs", confirmTimeoutMs}, {"allowForeignTarget", allowForeignTarget}, {"sha256", sha256}};
    if (system) o.insert("system", systemToJson(*system));
    return o;
}

std::optional<SwapPlan> SwapPlan::fromJson(const QJsonObject &o, QString *err)
{
    SwapPlan p;
    p.product = o.value("product").toString();
    p.package = o.value("package").toString();
    p.instDir = o.value("instDir").toString();
    p.from = o.value("from").toString();
    p.to = o.value("to").toString();
    p.mode = o.value("mode").toString(QStringLiteral("upgrade"));
    p.agentPid = o.value("agentPid").toInteger();
    p.restartCommand = strings(o.value("restartCommand"));
    p.stopCommand = strings(o.value("stopCommand"));
    p.waitExitMs = o.value("waitExitMs").toInt(p.waitExitMs);
    p.confirmTimeoutMs = o.value("confirmTimeoutMs").toInt(p.confirmTimeoutMs);
    p.allowForeignTarget = o.value("allowForeignTarget").toBool();
    p.sha256 = o.value("sha256").toString();
    if (o.contains("system")) p.system = systemFromJson(o.value("system").toObject());
    if (p.product.isEmpty() || p.package.isEmpty() || p.to.isEmpty()) {   // instDir may be empty: the script's InstallDir
        if (err) *err = QStringLiteral("swap plan is incomplete (product, package and to are required)");
        return std::nullopt;
    }
    return p;
}

QJsonObject SwapState::toJson() const
{
    return {{"phase", phaseName(phase)}, {"helperPid", helperPid}, {"error", error},
            {"installLog", installLogToJson(installLog)}, {"warnings", QJsonArray::fromStringList(warnings)}};
}

SwapState SwapState::fromJson(const QJsonObject &o)
{
    SwapState s;
    s.phase = parsePhase(o.value("phase").toString()).value_or(Phase::Failed);
    s.helperPid = o.value("helperPid").toInteger();
    s.error = o.value("error").toString();
    s.installLog = installLogFromJson(o.value("installLog").toArray());
    s.warnings = strings(o.value("warnings"));
    return s;
}

QString SwapDir::helperCopy() const
{
#ifdef Q_OS_WIN
    return path + QStringLiteral("/updraft-swap.exe");
#else
    return path + QStringLiteral("/updraft-swap");
#endif
}

bool SwapDir::writePlan(const SwapPlan &p, QString *err) const { return writeJsonDurable(plan(), p.toJson(), err); }
std::optional<SwapPlan> SwapDir::readPlan(QString *err) const
{
    const auto o = readJson(plan());
    if (!o) { if (err) *err = QStringLiteral("cannot read %1").arg(plan()); return std::nullopt; }
    return SwapPlan::fromJson(*o, err);
}
bool SwapDir::writeState(const SwapState &s, QString *err) const { return writeJsonDurable(state(), s.toJson(), err); }
std::optional<SwapState> SwapDir::readState() const
{
    const auto o = readJson(state());
    if (!o) return std::nullopt;
    return SwapState::fromJson(*o);
}
bool SwapDir::exists() const { return QFileInfo::exists(plan()); }

bool processAlive(qint64 pid)
{
    if (pid <= 0) return false;
#ifdef Q_OS_WIN
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!h) return false;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return alive;
#else
    return ::kill(pid_t(pid), 0) == 0 || errno == EPERM;
#endif
}

// ---------- FileJournalSink ----------
bool FileJournalSink::writeLine(const QJsonObject &o)
{
    QFile f(m_path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) return false;
    const QByteArray line = QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
    if (f.write(line) != line.size() || !f.flush()) return false;
    f.close();
    return uds::fsu::syncFile(m_path, nullptr);
}

bool FileJournalSink::append(const JournalEntry &e)
{
    return writeLine({{"t", "e"}, {"seq", e.seq}, {"op", e.op}, {"args", e.argsJson}, {"undo", e.undoJson}, {"status", e.status}});
}

bool FileJournalSink::setStatus(int seq, const QString &status) { return writeLine({{"t", "s"}, {"seq", seq}, {"status", status}}); }

QList<JournalEntry> FileJournalSink::load() const
{
    QList<JournalEntry> out;
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    while (!f.atEnd()) {
        const QByteArray line = f.readLine().trimmed();
        if (line.isEmpty()) continue;
        const QJsonObject o = QJsonDocument::fromJson(line).object();   // a torn last line (crash mid-write) parses as empty
        const QString t = o.value("t").toString();
        if (t == u"e") {
            JournalEntry e;
            e.seq = o.value("seq").toInt();
            e.op = o.value("op").toString();
            e.argsJson = o.value("args").toString();
            e.undoJson = o.value("undo").toString();
            e.status = o.value("status").toString();
            out << e;
        } else if (t == u"s") {
            for (JournalEntry &e : out) if (e.seq == o.value("seq").toInt()) e.status = o.value("status").toString();
        }
    }
    return out;
}

bool FileJournalSink::clear()
{
    return !QFileInfo::exists(m_path) || QFile::remove(m_path);
}

// ---------- SwapRunner ----------
bool SwapRunner::record(SwapState &s, Phase p)
{
    s.phase = p;
    QString err;
    if (!m_dir.writeState(s, &err)) {
        // Cannot persist progress: stop here rather than act without a record. Running the helper again resumes.
        s.error = QStringLiteral("cannot write %1: %2").arg(m_dir.state(), err);
        return false;
    }
    return !(m_faults.dieAfterRecording && *m_faults.dieAfterRecording == p);
}

void SwapRunner::runCommand(const QStringList &cmd, SwapState &s, const char *what)
{
    if (cmd.isEmpty()) return;
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(cmd.first(), cmd.mid(1));
    if (!p.waitForFinished(120000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
        s.warnings << QStringLiteral("%1 command failed: %2 %3").arg(QLatin1String(what), cmd.join(u' '), QString::fromLocal8Bit(p.readAll()).trimmed());
}

void SwapRunner::rollBack(SwapState &s, const SwapPlan &plan)
{
    runCommand(plan.stopCommand, s, "stop");
    FileJournalSink sink(m_dir.journal());
    uds::Journal journal(sink, m_dir.backup());
    const uds::RollbackReport rep = journal.rollback();   // idempotent: undone entries are skipped on a second pass
    s.warnings << rep.warnings;
    if (rep.ok) journal.commit();
    else s.error += (s.error.isEmpty() ? QString() : QStringLiteral("; ")) + QStringLiteral("rollback incomplete: ") + rep.warnings.join(QStringLiteral("; "));
}

SwapState SwapRunner::run()
{
    QString err;
    // The plan names commands to run and a package to install, usually as root: only follow one that nobody but this
    // user (or root) could have written. Nothing is written into a directory that fails the check.
    for (const QString &p : {m_dir.path, m_dir.plan()}) {
        if (!isTrustedPath(p, &err)) {
            SwapState refused;
            refused.phase = Phase::Failed;
            refused.error = QStringLiteral("refusing an untrusted swap directory: %1").arg(err);
            return refused;
        }
    }
    if (QFileInfo::exists(m_dir.state()) && !isTrustedPath(m_dir.state(), &err)) {
        SwapState refused;
        refused.phase = Phase::Failed;
        refused.error = QStringLiteral("refusing an untrusted swap directory: %1").arg(err);
        return refused;
    }
    SwapState s = m_dir.readState().value_or(SwapState{});
    const auto plan = m_dir.readPlan(&err);
    if (!plan) {
        s.error = err;
        s.phase = Phase::Failed;
        m_dir.writeState(s, nullptr);
        return s;
    }
    s.helperPid = QCoreApplication::applicationPid();

    for (;;) {
        switch (s.phase) {
        case Phase::Planned:
            if (!record(s, Phase::Waiting)) return s;
            break;
        case Phase::Waiting: {
            QElapsedTimer t;
            t.start();
            while (processAlive(plan->agentPid) && t.elapsed() < plan->waitExitMs) QThread::msleep(100);
            if (processAlive(plan->agentPid)) {
                s.error = QStringLiteral("the agent (pid %1) did not exit; nothing was changed").arg(plan->agentPid);
                record(s, Phase::Failed);
                return s;
            }
            if (!record(s, Phase::Installing)) return s;
            // fresh journal for this attempt
            FileJournalSink(m_dir.journal()).clear();
            setup::SetupOptions so;
            so.package = plan->package;
            so.trustedSha256 = plan->sha256;
            so.instDir = plan->instDir;
            so.silent = true;
            so.systemOverride = plan->system;
            so.allowForeignTarget = plan->allowForeignTarget;
            setup::SetupSession session(so);
            if (!session.load(&err)) {
                s.error = err;
                record(s, Phase::RolledBack);   // nothing was touched yet
                runCommand(plan->restartCommand, s, "restart");
                m_dir.writeState(s, nullptr);
                return s;
            }
            FileJournalSink sink(m_dir.journal());
            session.setJournal(&sink, m_dir.backup());
            session.setMode(plan->mode, plan->from);
            session.setCommitOnSuccess(false);
            uds::FaultInjection f;
            f.crashAtOp = m_faults.installCrashAtOp;
            f.failAtOp = m_faults.installFailAtOp;
            session.setFaults(f);
            const uds::RunResult r = session.install(nullptr);
            if (r.crashed) return s;   // test hook: "died" mid-install; the recorded phase is still `installing`
            s.warnings << r.warnings;
            if (!r.ok) {
                s.error = r.error;
                // the interpreter already replayed the journal; a second pass (in rollBack) is a no-op if it succeeded
                if (!record(s, Phase::RollingBack)) return s;
                break;
            }
            s.installLog = r.installLog;
            QFile::remove(m_dir.confirmed());
            if (!record(s, Phase::Starting)) return s;
            break;
        }
        case Phase::Installing:
            // Resumed after a crash during the install: undo whatever part of it happened.
            if (s.error.isEmpty()) s.error = QStringLiteral("the update was interrupted while installing");
            if (!record(s, Phase::RollingBack)) return s;
            break;
        case Phase::Starting: {
            runCommand(plan->restartCommand, s, "restart");
            QElapsedTimer t;
            t.start();
            while (!QFileInfo::exists(m_dir.confirmed()) && t.elapsed() < plan->confirmTimeoutMs) QThread::msleep(100);
            if (QFileInfo::exists(m_dir.confirmed()) && isTrustedPath(m_dir.confirmed(), nullptr)) {
                FileJournalSink sink(m_dir.journal());
                uds::Journal(sink, m_dir.backup()).commit();
                record(s, Phase::Committed);
                return s;
            }
            s.error = QStringLiteral("%1 %2 did not confirm within %3 s").arg(plan->product, plan->to).arg(plan->confirmTimeoutMs / 1000);
            if (!record(s, Phase::RollingBack)) return s;
            break;
        }
        case Phase::RollingBack:
            rollBack(s, *plan);
            s.installLog.clear();
            if (!record(s, Phase::RolledBack)) return s;
            runCommand(plan->restartCommand, s, "restart");   // the old version
            m_dir.writeState(s, nullptr);
            return s;
        case Phase::Committed:
        case Phase::RolledBack:
        case Phase::Failed:
            return s;
        }
    }
}

} // namespace updraft::swap
