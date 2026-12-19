#include "updraft/swap/Swap.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/TrustedPath.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Files.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/core/QtText.h"

#include <fstream>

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
    std::string why;
    if (uds::Files::syncFile(path.toStdString(), &why)) return true;
    if (err) *err = QString::fromStdString(why);
    return false;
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
    QJsonObject o;
    for (const auto &f : uds::SystemContext::fields()) o.insert(QLatin1String(f.name), QString::fromStdString(s.*f.member));
    return o;
}

// A state file written before appDirAdmin / appDirUser were saved leaves them empty, as the helper used to see them.
uds::SystemContext systemFromJson(const QJsonObject &o)
{
    uds::SystemContext s;
    for (const auto &f : uds::SystemContext::fields()) s.*f.member = o.value(QLatin1String(f.name)).toString().toStdString();
    return s;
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
            {"installLog", QtJson::toQt(InstallLogEntry::toJson(installLog))}, {"warnings", QJsonArray::fromStringList(warnings)}};
}

SwapState SwapState::fromJson(const QJsonObject &o)
{
    SwapState s;
    s.phase = parsePhase(o.value("phase").toString()).value_or(Phase::Failed);
    s.helperPid = o.value("helperPid").toInteger();
    s.error = o.value("error").toString();
    s.installLog = InstallLogEntry::fromJsonArray(QtJson::fromQt(o.value("installLog").toArray()));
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
// One compact JSON object per line, synced after each: {"t":"e",...} adds an entry, {"t":"s",...} changes a status.
bool FileJournalSink::writeLine(const base::Json &o)
{
    const std::string path = m_path.toStdString();
    {
        std::ofstream f(base::Fs::path(path), std::ios::binary | std::ios::app);
        if (!f) return false;
        f << o.dump() << '\n';
        f.flush();
        if (!f) return false;
    }
    return uds::Files::syncFile(path, nullptr);
}

bool FileJournalSink::append(const uds::JournalEntry &e)
{
    return writeLine(base::Json().set("t", "e").set("seq", e.seq).set("op", e.op).set("args", e.argsJson).set("undo", e.undoJson).set("status", e.status));
}

bool FileJournalSink::setStatus(int seq, const std::string &status)
{
    return writeLine(base::Json().set("t", "s").set("seq", seq).set("status", status));
}

std::vector<uds::JournalEntry> FileJournalSink::load() const
{
    std::vector<uds::JournalEntry> out;
    std::ifstream f(base::Fs::path(m_path.toStdString()), std::ios::binary);
    std::string line;
    while (std::getline(f, line)) {
        const auto o = base::Json::parse(base::Text::trimmed(line));   // a torn last line (crash mid-write) does not parse
        if (!o || !o->isObject()) continue;
        const std::string &t = (*o)["t"].asString();
        const int seq = int((*o)["seq"].asNumber());
        if (t == "e") {
            out.push_back({0, seq, (*o)["op"].asString(), (*o)["args"].asString(), (*o)["undo"].asString(), (*o)["status"].asString()});
        } else if (t == "s") {
            for (uds::JournalEntry &e : out) if (e.seq == seq) e.status = (*o)["status"].asString();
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
    uds::Journal journal(sink, m_dir.backup().toStdString());
    const uds::RollbackReport rep = journal.rollback();   // idempotent: undone entries are skipped on a second pass
    const QStringList warnings = QtText::fromStd(rep.warnings);
    s.warnings << warnings;
    if (rep.ok) journal.commit();
    else s.error += (s.error.isEmpty() ? QString() : QStringLiteral("; ")) + QStringLiteral("rollback incomplete: ") + warnings.join(QStringLiteral("; "));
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
            so.package = plan->package.toStdString();
            so.trustedSha256 = plan->sha256.toStdString();
            so.instDir = plan->instDir.toStdString();
            so.silent = true;
            so.systemOverride = plan->system;
            so.allowForeignTarget = plan->allowForeignTarget;
            setup::SetupSession session(so);
            if (std::string loadErr; !session.load(&loadErr)) {
                s.error = QString::fromStdString(loadErr);
                record(s, Phase::RolledBack);   // nothing was touched yet
                runCommand(plan->restartCommand, s, "restart");
                m_dir.writeState(s, nullptr);
                return s;
            }
            FileJournalSink sink(m_dir.journal());
            session.setJournal(&sink, m_dir.backup().toStdString());
            session.setMode(plan->mode.toStdString(), plan->from.toStdString());
            session.setCommitOnSuccess(false);
            uds::FaultInjection f;
            f.crashAtOp = m_faults.installCrashAtOp;
            f.failAtOp = m_faults.installFailAtOp;
            session.setFaults(f);
            const uds::RunResult r = session.install(nullptr);
            if (r.crashed) return s;   // test hook: "died" mid-install; the recorded phase is still `installing`
            for (const std::string &w : r.warnings) s.warnings << QString::fromStdString(w);
            if (!r.ok) {
                s.error = QString::fromStdString(r.error);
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
                uds::Journal(sink, m_dir.backup().toStdString()).commit();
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
            runCommand(plan->restartCommand, s, "restart");   // the old version
            // The terminal phase is the last write: the agent forgets the swap directory as soon as it reads it.
            record(s, Phase::RolledBack);
            return s;
        case Phase::Committed:
        case Phase::RolledBack:
        case Phase::Failed:
            return s;
        }
    }
}

} // namespace updraft::swap
