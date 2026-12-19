#include "Session.h"
#include "QtOpView.h"
#include "updraft/uds/FsUtil.h"
#include "Prerequisites.h"

#include <map>
#include <set>
#include <tuple>

namespace updraft::uds {

using namespace internal;

namespace {

struct Replayer {
    LogReplayFn fn;
    bool deferred = false;
};

void replayFile(OpEnv &raw, const InstallLogEntry &entry, QStringList &warnings, bool &crash)
{
    QtEnv env(raw);
    const QtLogEntry e(entry);
    OpOutcome out;
    std::string err;
    if (!removePathJournaled(raw, "Uninstall", entry.target, &err, &out)) {
        if (out.crash) crash = true;
        else warnings << QStringLiteral("could not remove %1: %2").arg(e.target, QString::fromStdString(err));
    }
}

// Leftovers of locked files that were moved aside: delete now, else at the next restart.
void replayPendingDelete(OpEnv &raw, const InstallLogEntry &entry, QStringList &warnings, bool &)
{
    QtEnv env(raw);
    const QtLogEntry e(entry);
    if (!fsu::existsAny(e.target)) return;
    if (!env.isBusy(e.target) && Files::removeFileOrLink(e.target.toStdString())) return;
    fsu::deleteAtReboot(e.target);
    env.setVar(QStringLiteral("REBOOT_REQUIRED"), QStringLiteral("1"));
    warnings << QStringLiteral("%1 is still in use; it will be removed after a restart").arg(e.target);
}

void replayDir(OpEnv &raw, const InstallLogEntry &entry, QStringList &warnings, bool &crash)
{
    QtEnv env(raw);
    const QtLogEntry e(entry);
    bool nonEmpty = false;
    OpOutcome out;
    std::string err;
    if (!removeEmptyDirJournaled(raw, entry.target, &nonEmpty, &err, &out)) {
        if (out.crash) crash = true;
        else warnings << QStringLiteral("could not remove directory %1: %2").arg(e.target, QString::fromStdString(err));
    } else if (nonEmpty) {
        warnings << QStringLiteral("left %1 in place (it contains files that were not installed by this package)").arg(e.target);
    }
}

void replayEnvPath(OpEnv &raw, const InstallLogEntry &entry, QStringList &warnings, bool &crash)
{
    QtEnv env(raw);
    const QtLogEntry e(entry);
    std::string err;
    if (!envPathChange(raw, "remove", entry.meta, entry.target, &err) && !(crash = env.crashed))
        warnings << QStringLiteral("could not undo PATH entry %1: %2").arg(e.target, QString::fromStdString(err));
}

void replayEnvVar(OpEnv &raw, const InstallLogEntry &entry, QStringList &warnings, bool &crash)
{
    QtEnv env(raw);
    const QtLogEntry e(entry);
    std::string err;
    if (!envVarChange(raw, false, entry.meta, entry.target, {}, &err) && !(crash = env.crashed))
        warnings << QStringLiteral("could not remove variable %1: %2").arg(e.target, QString::fromStdString(err));
}

std::map<std::string, Replayer> &replayers()
{
    static std::map<std::string, Replayer> r = {
        {"file", {replayFile, false}},
        {"symlink", {replayFile, false}},
        {"pending_delete", {replayPendingDelete, false}},
        {"dir", {replayDir, true}},
        {"envpath", {replayEnvPath, false}},
        {"envvar", {replayEnvVar, false}},
    };
    return r;
}

// Runs one entry with the same progress / fault-injection bookkeeping as a script op.
Flow replayOne(Machine &m, const Replayer &r, const InstallLogEntry &e, int index, int total)
{
    m.env.opIndex = m.opCounter++;
    m.host.progress(index, total, QString::fromStdString(e.kind + ' ' + e.target));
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
Flow replayEntries(Session &s, const InstallLog &entries, int *n, int total)
{
    Machine &m = s.machine;
    FlowChain c;
    InstallLog deferred;
    for (int i = int(entries.size()) - 1; i >= 0 && c.ok(); --i) {
        const InstallLogEntry &e = entries[i];
        if (s.host.cancelled()) { m.error = QStringLiteral("cancelled"); c.step(Flow::Cancel); break; }
        const auto it = replayers().find(e.kind);
        if (it == replayers().end()) {
            m.warnings << QStringLiteral("unknown install-log entry kind '%1' skipped").arg(QString::fromStdString(e.kind));
            continue;
        }
        if (it->second.deferred) { deferred.push_back(e); continue; }
        c.step(replayOne(m, it->second, e, (*n)++, total));
    }
    std::sort(deferred.begin(), deferred.end(), [](const InstallLogEntry &a, const InstallLogEntry &b) { return a.target.size() > b.target.size(); });
    std::set<std::tuple<std::string, std::string, std::string>> seen;
    for (const InstallLogEntry &e : deferred) {
        if (!c.ok()) break;
        if (!seen.insert({e.kind, e.target, e.meta}).second) continue;
        c.step(replayOne(m, replayers().at(e.kind), e, (*n)++, total));
    }
    return c.flow;
}

} // namespace

void registerLogReplayer(const QString &kind, LogReplayFn fn, bool deferred) { replayers()[kind.toStdString()] = {std::move(fn), deferred}; }

RunResult Interpreter::uninstall(const Program &program, const InstallLog &log, const RunOptions &optIn)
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

RunResult Interpreter::modify(const Program &program, const InstallLog &log, const QStringList &remove, const QStringList &add,
                              const RunOptions &optIn)
{
    RunOptions opt = optIn;
    opt.mode = QStringLiteral("modify");
    opt.selectionGiven = true;
    opt.selectedSections = add;   // sectionSelected() for the sections that run
    auto in = [](const QStringList &l, const SectionIR &sec) {
        for (const QString &k : l)
            if (sectionNamed(k, sec)) return true;
        return false;
    };
    InstallLog kept;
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
            s.host.detail(QStringLiteral("Removing section: %1").arg(QString::fromStdString(sec.name)));
            if (program.functionIndex("un." + key.toStdString()) >= 0) c.step(m.runCallback(QStringLiteral("un.") + key));
            InstallLog mine;
            InstallLog rest;
            for (const InstallLogEntry &e : kept) (QString::fromStdString(e.section).compare(key, Qt::CaseInsensitive) == 0 ? mine : rest).push_back(e);
            if (c.ok()) c.step(replayEntries(s, mine, &n, m.opEstimate));
            // a folder another section still uses stays in place; it stays in the log too, so uninstall removes it later
            for (InstallLogEntry e : mine)
                if ((e.kind == "dir" || e.kind == "pending_delete") && Files::existsAny(e.target)) { e.section.clear(); rest.push_back(e); }
            kept = rest;
        }
        for (const SectionIR &sec : program.sections) {
            if (!c.ok()) break;
            if (!in(add, sec)) continue;
            s.host.detail(QStringLiteral("Section: %1").arg(sec.name));
            m.env.currentSection = sectionKey(sec).toStdString();
            const Flow f = m.runCode(sec.code, 0);
            m.env.currentSection.clear();
            c.step(f == Flow::Return ? Flow::Next : f);
        }
        if (c.ok()) c.step(m.runCallback(QStringLiteral(".onModifySuccess")));
        return c.flow;
    });
    if (result.ok) {
        InstallLog merged = kept;
        merged.insert(merged.end(), result.installLog.begin(), result.installLog.end());
        result.installLog = merged;
    }
    return result;
}

} // namespace updraft::uds
