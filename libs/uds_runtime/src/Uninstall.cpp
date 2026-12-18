#include "Session.h"
#include "Prerequisites.h"

#include <QFile>
#include <QMap>

namespace updraft::uds {

using namespace internal;

namespace {

struct Replayer {
    LogReplayFn fn;
    bool deferred = false;
};

void replayFile(OpEnv &env, const InstallLogEntry &e, QStringList &warnings, bool &crash)
{
    OpOutcome out;
    QString err;
    if (!removePathJournaled(env, QStringLiteral("Uninstall"), e.target, &err, &out)) {
        if (out.crash) crash = true;
        else warnings << QStringLiteral("could not remove %1: %2").arg(e.target, err);
    }
}

// Leftovers of locked files that were moved aside: delete now, else at the next restart.
void replayPendingDelete(OpEnv &env, const InstallLogEntry &e, QStringList &warnings, bool &)
{
    if (!fsu::existsAny(e.target)) return;
    if (!env.isBusy(e.target) && QFile::remove(e.target)) return;
    fsu::deleteAtReboot(e.target);
    env.setVar(QStringLiteral("REBOOT_REQUIRED"), QStringLiteral("1"));
    warnings << QStringLiteral("%1 is still in use; it will be removed after a restart").arg(e.target);
}

void replayDir(OpEnv &env, const InstallLogEntry &e, QStringList &warnings, bool &crash)
{
    bool nonEmpty = false;
    OpOutcome out;
    QString err;
    if (!removeEmptyDirJournaled(env, e.target, &nonEmpty, &err, &out)) {
        if (out.crash) crash = true;
        else warnings << QStringLiteral("could not remove directory %1: %2").arg(e.target, err);
    } else if (nonEmpty) {
        warnings << QStringLiteral("left %1 in place (it contains files that were not installed by this package)").arg(e.target);
    }
}

void replayEnvPath(OpEnv &env, const InstallLogEntry &e, QStringList &warnings, bool &crash)
{
    QString err;
    if (!envPathChange(env, QStringLiteral("remove"), e.meta, e.target, &err) && !(crash = env.crashed))
        warnings << QStringLiteral("could not undo PATH entry %1: %2").arg(e.target, err);
}

void replayEnvVar(OpEnv &env, const InstallLogEntry &e, QStringList &warnings, bool &crash)
{
    QString err;
    if (!envVarChange(env, false, e.meta, e.target, {}, &err) && !(crash = env.crashed))
        warnings << QStringLiteral("could not remove variable %1: %2").arg(e.target, err);
}

QMap<QString, Replayer> &replayers()
{
    static QMap<QString, Replayer> r = {
        {QStringLiteral("file"), {replayFile, false}},
        {QStringLiteral("symlink"), {replayFile, false}},
        {QStringLiteral("pending_delete"), {replayPendingDelete, false}},
        {QStringLiteral("dir"), {replayDir, true}},
        {QStringLiteral("envpath"), {replayEnvPath, false}},
        {QStringLiteral("envvar"), {replayEnvVar, false}},
    };
    return r;
}

// Runs one entry with the same progress / fault-injection bookkeeping as a script op.
Flow replayOne(Machine &m, const Replayer &r, const InstallLogEntry &e, int index, int total)
{
    m.env.opIndex = m.opCounter++;
    m.host.progress(index, total, e.kind + u' ' + e.target);
    bool crash = false;
    r.fn(m.env, e, m.warnings, crash);
    if (crash || m.opt.fault.crashAtOp == m.env.opIndex) return Flow::Crash;
    if (m.opt.fault.failAtOp == m.env.opIndex) {
        m.error = QStringLiteral("injected failure after op %1").arg(m.env.opIndex);
        return Flow::Fail;
    }
    return Flow::Next;
}

// Removes `entries` the way uninstall does: last installed first, directories (deferred kinds) after everything else,
// deepest first. Failures to remove are warnings.
Flow replayEntries(Session &s, const QList<InstallLogEntry> &entries, int *n, int total)
{
    Machine &m = s.machine;
    FlowChain c;
    QList<InstallLogEntry> deferred;
    for (int i = int(entries.size()) - 1; i >= 0 && c.ok(); --i) {
        const InstallLogEntry &e = entries[i];
        if (s.host.cancelled()) { m.error = QStringLiteral("cancelled"); c.step(Flow::Cancel); break; }
        const auto it = replayers().constFind(e.kind);
        if (it == replayers().cend()) {
            m.warnings << QStringLiteral("unknown install-log entry kind '%1' skipped").arg(e.kind);
            continue;
        }
        if (it->deferred) { deferred << e; continue; }
        c.step(replayOne(m, *it, e, (*n)++, total));
    }
    std::sort(deferred.begin(), deferred.end(), [](const InstallLogEntry &a, const InstallLogEntry &b) { return a.target.size() > b.target.size(); });
    QSet<QString> seen;
    for (const InstallLogEntry &e : deferred) {
        if (!c.ok()) break;
        if (seen.contains(e.kind + u'\0' + e.target + u'\0' + e.meta)) continue;
        seen.insert(e.kind + u'\0' + e.target + u'\0' + e.meta);
        c.step(replayOne(m, *replayers().constFind(e.kind), e, (*n)++, total));
    }
    return c.flow;
}

} // namespace

void registerLogReplayer(const QString &kind, LogReplayFn fn, bool deferred) { replayers().insert(kind, {std::move(fn), deferred}); }

RunResult Interpreter::uninstall(const Program &program, const QList<InstallLogEntry> &log, const RunOptions &optIn)
{
    RunOptions opt = optIn;
    opt.mode = QStringLiteral("uninstall");

    RunResult result = runSession(program, opt, opt.mode, QString(), [&](Session &s) {
        Machine &m = s.machine;
        m.opEstimate = std::max<int>(1, int(log.size()));

        FlowChain c;
        c.step(m.runCallback(QStringLiteral("un.onInit")));
        if (c.ok()) c.step(m.runCallback(QStringLiteral("un.onUninstall")));

        // Automatic removal driven by the install log. Failures are warnings: an uninstaller removes as much
        // as it can rather than aborting half way.
        int n = 0;
        if (c.ok()) c.step(replayEntries(s, log, &n, int(log.size())));
        if (c.ok()) c.step(m.runCallback(QStringLiteral("un.onUninstSuccess")));
        return c.flow;
    });
    result.installLog.clear();   // an uninstall leaves nothing installed; ops run by un.* callbacks must not be persisted
    return result;
}

RunResult Interpreter::modify(const Program &program, const QList<InstallLogEntry> &log, const QStringList &remove, const QStringList &add,
                              const RunOptions &optIn)
{
    RunOptions opt = optIn;
    opt.mode = QStringLiteral("modify");
    opt.selectionGiven = true;
    opt.selectedSections = add;   // sectionSelected() for the sections that run
    auto in = [](const QStringList &l, const SectionIR &sec) {
        for (const QString &k : l)
            if (k.compare(sec.id, Qt::CaseInsensitive) == 0 || k.compare(sec.name, Qt::CaseInsensitive) == 0) return true;
        return false;
    };
    QList<InstallLogEntry> kept;
    RunResult result = runSession(program, opt, opt.mode, QStringLiteral(".onInstFailed"), [&](Session &s) {
        Machine &m = s.machine;
        int est = 0;
        for (const SectionIR &sec : program.sections) if (in(add, sec)) est += Machine::countOps(sec.code);
        m.opEstimate = std::max<int>(1, est + int(log.size()));
        kept = log;

        FlowChain c;
        c.step(ensureRequirements(m));
        c.step(m.runCallback(QStringLiteral(".onInit")));
        int n = 0;
        for (int i = int(program.sections.size()) - 1; i >= 0 && c.ok(); --i) {
            const SectionIR &sec = program.sections[i];
            if (!in(remove, sec) || sec.required) continue;
            const QString key = sectionKey(sec);
            s.host.detail(QStringLiteral("Removing section: %1").arg(sec.name));
            if (program.functionIndex(QStringLiteral("un.") + key) >= 0) c.step(m.runCallback(QStringLiteral("un.") + key));
            QList<InstallLogEntry> mine;
            QList<InstallLogEntry> rest;
            for (const InstallLogEntry &e : std::as_const(kept)) (e.section.compare(key, Qt::CaseInsensitive) == 0 ? mine : rest) << e;
            if (c.ok()) c.step(replayEntries(s, mine, &n, m.opEstimate));
            // a folder another section still uses stays in place; it stays in the log too, so uninstall removes it later
            for (InstallLogEntry e : std::as_const(mine))
                if ((e.kind == u"dir" || e.kind == u"pending_delete") && fsu::existsAny(e.target)) { e.section.clear(); rest << e; }
            kept = rest;
        }
        for (const SectionIR &sec : program.sections) {
            if (!c.ok()) break;
            if (!in(add, sec)) continue;
            s.host.detail(QStringLiteral("Section: %1").arg(sec.name));
            m.env.currentSection = sectionKey(sec);
            const Flow f = m.runCode(sec.code, 0);
            m.env.currentSection.clear();
            c.step(f == Flow::Return ? Flow::Next : f);
        }
        if (c.ok()) c.step(m.runCallback(QStringLiteral(".onModifySuccess")));
        return c.flow;
    });
    if (result.ok) {
        QList<InstallLogEntry> merged = kept;
        merged += result.installLog;
        result.installLog = merged;
    }
    return result;
}

} // namespace updraft::uds
