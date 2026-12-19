#pragma once
#include <set>
#include <tuple>
// Internal: pieces shared by install and uninstall runs (DRY).
#include "Machine.h"
#include "updraft/base/Crypto.h"

namespace updraft::uds::internal {

inline bool backupDirOk(const RunOptions &o, std::string *err)
{
    if (o.journalSink && o.journalSink->durable() && o.backupDir.isEmpty()) {
        *err = "a persistent journal needs an explicit backupDir (use Journal::backupDirFor)";
        return false;
    }
    return true;
}

// <temp>/updraft-backup-<12 random hex digits>, unless the caller named one.
inline std::string defaultBackupDir(const RunOptions &o)
{
    if (!o.backupDir.isEmpty()) return o.backupDir.toStdString();
    return o.system.temp + "/updraft-backup-" + base::Crypto::toHex(base::Crypto::randomBytes(6));
}

// What the install log and the install record call a section: its id, else its name.
inline std::string sectionKey(const SectionIR &s) { return s.id.empty() ? s.name : s.id; }

// A section named in a selection: by id or name, Unicode case-insensitively.
inline bool sectionNamed(const std::string &sel, const SectionIR &s)
{
    return base::Text::equalsIgnoreCase(sel, s.id) || base::Text::equalsIgnoreCase(sel, s.name);
}

inline bool sectionNamedIn(const QStringList &list, const SectionIR &s)
{
    for (const QString &sel : list)
        if (sectionNamed(sel.toStdString(), s)) return true;
    return false;
}

inline bool sectionSelected(const SectionIR &s, const RunOptions &o)
{
    if (s.required) return true;
    if (!o.selectionGiven) return !s.optional;
    return sectionNamedIn(o.selectedSections, s);
}

// QStringList::removeDuplicates: the first of each stays, in order.
inline void removeDuplicates(std::vector<std::string> &l)
{
    std::set<std::string> seen;
    std::erase_if(l, [&](const std::string &s) { return !seen.insert(s).second; });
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
inline RunResult finish(Machine &m, Journal &journal, Flow flow, const RunOptions &opt, const std::string &failCallback)
{
    RunResult r;
    r.opsExecuted = m.opCounter;
    r.journalRows = m.env.rows;
    r.rebootRequired = m.env.var("REBOOT_REQUIRED") == "1";
    r.errorFile = QString::fromStdString(m.errorFile);
    r.errorLine = m.errorLine;
    std::vector<std::string> warnings = m.warnings;
    std::string error = m.error;
    if (flow == Flow::Crash) {
        r.warnings = Machine::qtList(warnings);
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
        std::vector<std::string> followUps = m.env.followUps;
        removeDuplicates(followUps);
        r.followUps = Machine::qtList(followUps);
        r.warnings = Machine::qtList(warnings);
        r.error = QString::fromStdString(error);
        return r;
    }
    r.cancelled = flow == Flow::Cancel;
    if (opt.autoRollback) {
        r.rollback = journal.rollback();
        r.rolledBack = r.rollback.ok;
        if (!failCallback.empty()) {
            const Flow f = m.runCallback(failCallback);
            if (f == Flow::Fail) warnings.push_back(failCallback + " failed: " + m.error);
        }
        if (r.rollback.ok) journal.commit();
        warnings.insert(warnings.end(), m.warnings.begin(), m.warnings.end());
        removeDuplicates(warnings);
    }
    r.warnings = Machine::qtList(warnings);
    r.error = flow == Flow::Cancel ? QStringLiteral("cancelled") : QString::fromStdString(error);
    return r;
}


// Template Method: both run kinds share setup (host, journal, backup check, machine init), a kind-specific body
// that drives the machine, and the common wrap-up in finish().
class Session {
public:
    Session(const Program &program, const RunOptions &opt, const std::string &mode)
        : host(opt.host ? *opt.host : m_defaultHost),
          journal(opt.journalSink ? *opt.journalSink : m_memSink, defaultBackupDir(opt)),
          machine(program, opt, host, journal)
    {
        machine.init(mode);
    }

    // Returns false (with *err) when the run must not start.
    bool prepare(const RunOptions &opt, std::string *err) { return backupDirOk(opt, err) && machine.resolveInstDir(err) && machine.applyPresets(err); }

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
RunResult runSession(const Program &program, const RunOptions &opt, const std::string &mode, const std::string &failCallback, Body body)
{
    Session s(program, opt, mode);
    std::string err;
    if (!s.prepare(opt, &err)) {
        RunResult r;
        r.error = QString::fromStdString(err);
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
