// +--------------------------------------------------------------------------------------------------+
// | File:        Session.h                                                                           |
// | Description: Template Method: both run kinds share setup (host, journal, backup check, machine   |
// |              init), a kind-specific body that drives the machine, and the common wrap-up in      |
// |              finish().                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Flow.h"
#include "Machine.h"
#include "updraft/base/Crypto.h"
#include "updraft/uds/MemoryJournalSink.h"
#include "updraft/uds/RunResult.h"

#include <algorithm>
#include <set>
#include <tuple>

// Internal: pieces shared by install and uninstall runs (DRY).
namespace updraft::uds::internal
{

inline bool backupDirOk(const RunOptions& o, std::string* err)
{
    if (o.journalSink && o.journalSink->durable() && o.backupDir.empty())
    {
        *err = "a persistent journal needs an explicit backupDir (use Journal::backupDirFor)";

        return false;
    }

    return true;
}

// <temp>/updraft-backup-<12 random hex digits>, unless the caller named one.
inline std::string defaultBackupDir(const RunOptions& o)
{
    if (!o.backupDir.empty())
    {
        return o.backupDir;
    }

    return o.system.temp + "/updraft-backup-" + base::Crypto::toHex(base::Crypto::randomBytes(6));
}

// What the install log and the install record call a section: its id, else its name.
inline std::string sectionKey(const SectionIR& s)
{
    return s.id.empty() ? s.name : s.id;
}

// A section named in a selection: by id or name, Unicode case-insensitively.
inline bool sectionNamed(const std::string& sel, const SectionIR& s)
{
    return base::Text::equalsIgnoreCase(sel, s.id) || base::Text::equalsIgnoreCase(sel, s.name);
}

inline bool sectionNamedIn(const std::vector<std::string>& list, const SectionIR& s)
{
    const auto matches = [&](const std::string& sel)
    {
        return sectionNamed(sel, s);
    };

    return std::any_of(list.begin(), list.end(), matches);
}

inline bool sectionSelected(const SectionIR& s, const RunOptions& o)
{
    if (s.required)
    {
        return true;
    }

    if (!o.selectionGiven)
    {
        return !s.optional;
    }

    return sectionNamedIn(o.selectedSections, s);
}

// Drops repeats: the first of each stays, in order.
inline void removeDuplicates(std::vector<std::string>& l)
{
    std::set<std::string> seen;

    const auto matches = [&](const std::string& s)
    {
        return !seen.insert(s).second;
    };

    std::erase_if(l, matches);
}

inline void dedupe(InstallLog* log)
{
    std::set<std::tuple<std::string, std::string, std::string>> seen;
    InstallLog out;

    for (const InstallLogEntry& e : *log)
    {
        if (seen.insert({ e.kind, e.target, e.meta }).second)
        {
            out.push_back(e);
        }
    }

    *log = std::move(out);
}

inline void warnOfFilesInUse(const std::vector<std::string>& used, std::vector<std::string>& warnings)
{
    if (used.size() == 1)
    {
        warnings.push_back(used.front() + " is in use; the old copy will be removed after a restart");
    }
    else if (!used.empty())
    {
        warnings.push_back(std::to_string(used.size()) +
                           " files are in use; their old copies will be removed after a restart");
    }
}

// Common wrap-up for both run kinds: maps the flow to a RunResult, rolls back, commits.
inline RunResult finish(Machine& m, Journal& journal, Flow flow, const RunOptions& opt, const std::string& failCallback)
{
    RunResult result;
    result.opsExecuted = m.opCounter;
    result.journalRows = m.env.rows;
    result.rebootRequired = m.env.var("REBOOT_REQUIRED") == "1";
    result.errorFile = m.errorFile;
    result.errorLine = m.errorLine;
    std::vector<std::string> warnings = m.warnings;

    warnOfFilesInUse(m.env.inUse, warnings);

    std::string error = m.error;

    if (flow == Flow::Crash)
    {
        result.warnings = warnings;
        result.crashed = true;
        result.error = "injected crash";
        return result;
    }

    if (flow == Flow::Next || flow == Flow::Return || flow == Flow::Quit)
    {
        result.ok = true;
        result.quit = flow == Flow::Quit;

        if (opt.commitOnSuccess)
        {
            journal.commit();
        }

        dedupe(&m.log);
        result.installLog = m.log;

        std::vector<std::string> followUps = m.env.followUps;

        removeDuplicates(followUps);
        result.followUps = followUps;
        result.warnings = warnings;
        result.error = error;
        return result;
    }

    result.cancelled = flow == Flow::Cancel;

    if (opt.autoRollback)
    {
        result.rollback = journal.rollback();
        result.rolledBack = result.rollback.ok;

        if (!failCallback.empty() && m.runCallback(failCallback) == Flow::Fail)
        {
            warnings.push_back(failCallback + " failed: " + m.error);
        }

        if (result.rollback.ok)
        {
            journal.commit();
        }

        warnings.insert(warnings.end(), m.warnings.begin(), m.warnings.end());
        removeDuplicates(warnings);
    }

    result.warnings = warnings;
    result.error = flow == Flow::Cancel ? std::string("cancelled") : error;
    return result;
}

// Template Method: both run kinds share setup (host, journal, backup check, machine init), a kind-specific body
// that drives the machine, and the common wrap-up in finish().
class Session
{
public:
    Session(const Program& program, const RunOptions& opt, const std::string& mode)
        : host(opt.host ? *opt.host : m_defaultHost),
          journal(opt.journalSink ? *opt.journalSink : m_memSink, defaultBackupDir(opt)),
          machine(program, opt, host, journal)
    {
        machine.init(mode);
    }

    // Returns false (with *err) when the run must not start.
    bool prepare(const RunOptions& opt, std::string* err)
    {
        return backupDirOk(opt, err) && machine.resolveInstDir(err) && machine.applyPresets(err);
    }

private:
    Host m_defaultHost; // declared first: the members below borrow these
    MemoryJournalSink m_memSink;

public:
    Host& host;
    Journal journal;
    Machine machine;
};

// Runs `body` on a prepared session and wraps up. `body` returns the final Flow.
template <typename Body>
RunResult runSession(const Program& program, const RunOptions& opt, const std::string& mode,
                     const std::string& failCallback, Body body)
{
    Session session(program, opt, mode);

    std::string err;
    if (!session.prepare(opt, &err))
    {
        RunResult result;
        result.error = err;

        return result;
    }

    const Flow flow = body(session);

    return finish(session.machine, session.journal, flow, opt, failCallback);
}

} // namespace updraft::uds::internal
