#pragma once
#include <set>
#include <tuple>
// Internal: pieces shared by install and uninstall runs (DRY).
#include "updraft/core/QtText.h"
#include "Machine.h"

namespace updraft::uds::internal {

inline bool backupDirOk(const RunOptions &o, QString *err)
{
    if (o.journalSink && o.journalSink->durable() && o.backupDir.isEmpty()) {
        *err = QStringLiteral("a persistent journal needs an explicit backupDir (use Journal::backupDirFor)");
        return false;
    }
    return true;
}

inline QString defaultBackupDir(const RunOptions &o)
{
    return o.backupDir.isEmpty()
        ? QtText::fromStd(o.system.temp) + QStringLiteral("/updraft-backup-") + QUuid::createUuid().toString(QUuid::Id128).left(12)
        : o.backupDir;
}

// What the install log and the install record call a section: its id, else its name.
inline QString sectionKey(const SectionIR &s) { return QString::fromStdString(s.id.empty() ? s.name : s.id); }

// A section named in a selection: by id or name, Unicode case-insensitively.
inline bool sectionNamed(const QString &sel, const SectionIR &s)
{
    return sel.compare(QString::fromStdString(s.id), Qt::CaseInsensitive) == 0 || sel.compare(QString::fromStdString(s.name), Qt::CaseInsensitive) == 0;
}

inline bool sectionSelected(const SectionIR &s, const RunOptions &o)
{
    if (s.required) return true;
    if (!o.selectionGiven) return !s.optional;
    for (const QString &sel : o.selectedSections)
        if (sectionNamed(sel, s)) return true;
    return false;
}

inline void dedupe(InstallLog *log)
{
    std::set<std::tuple<std::string, std::string, std::string>> seen;
    InstallLog out;
    for (const InstallLogEntry &e : *log)
        if (seen.insert({e.kind, e.target, e.meta}).second) out.push_back(e);
    *log = std::move(out);
}

// Common wrap-up for both run kinds: maps the flow to a RunResult, rolls back, commits.
inline RunResult finish(Machine &m, Journal &journal, Flow flow, const RunOptions &opt, const QString &failCallback)
{
    RunResult r;
    r.opsExecuted = m.opCounter;
    r.journalRows = m.env.rows;
    r.warnings = m.warnings;
    r.error = m.error;
    r.rebootRequired = m.env.var("REBOOT_REQUIRED") == "1";
    r.errorFile = m.errorFile;
    r.errorLine = m.errorLine;
    if (flow == Flow::Crash) {
        r.crashed = true;
        r.error = QStringLiteral("injected crash");
        return r;
    }
    if (flow == Flow::Next || flow == Flow::Return || flow == Flow::Quit) {
        r.ok = true;
        r.quit = flow == Flow::Quit;
        if (opt.commitOnSuccess) journal.commit();
        dedupe(&m.log);
        r.installLog = m.log;
        for (const std::string &f : m.env.followUps) r.followUps << QString::fromStdString(f);
        r.followUps.removeDuplicates();
        return r;
    }
    r.cancelled = flow == Flow::Cancel;
    if (opt.autoRollback) {
        r.rollback = journal.rollback();
        r.rolledBack = r.rollback.ok;
        if (!failCallback.isEmpty()) {
            const Flow f = m.runCallback(failCallback);
            if (f == Flow::Fail) r.warnings << QStringLiteral("%1 failed: %2").arg(failCallback, m.error);
        }
        if (r.rollback.ok) journal.commit();
        r.warnings << m.warnings;
        r.warnings.removeDuplicates();
    }
    r.error = flow == Flow::Cancel ? QStringLiteral("cancelled") : r.error;
    return r;
}


// Template Method: both run kinds share setup (host, journal, backup check, machine init), a kind-specific body
// that drives the machine, and the common wrap-up in finish().
class Session {
public:
    Session(const Program &program, const RunOptions &opt, const QString &mode)
        : host(opt.host ? *opt.host : m_defaultHost),
          journal(opt.journalSink ? *opt.journalSink : m_memSink, defaultBackupDir(opt).toStdString()),
          machine(program, opt, host, journal)
    {
        machine.init(mode);
    }

    // Returns false (with *err) when the run must not start.
    bool prepare(const RunOptions &opt, QString *err) { return backupDirOk(opt, err) && machine.resolveInstDir(err) && machine.applyPresets(err); }

private:
    Host m_defaultHost;            // declared first: the members below borrow these
    MemoryJournalSink m_memSink;

public:
    Host &host;
    Journal journal;
    Machine machine;
};

// Runs `body` on a prepared session and wraps up. `body` returns the final Flow.
template <typename Body>
RunResult runSession(const Program &program, const RunOptions &opt, const QString &mode, const QString &failCallback, Body body)
{
    Session s(program, opt, mode);
    QString err;
    if (!s.prepare(opt, &err)) {
        RunResult r;
        r.error = err;
        return r;
    }
    const Flow flow = body(s);
    return finish(s.machine, s.journal, flow, opt, failCallback);
}

// Callback sequencing helper: the first non-Next flow wins, later steps are skipped.
struct FlowChain {
    Flow flow = Flow::Next;
    bool ok() const { return flow == Flow::Next; }
    void step(Flow f) { if (flow == Flow::Next) flow = f; }
};

} // namespace updraft::uds::internal
