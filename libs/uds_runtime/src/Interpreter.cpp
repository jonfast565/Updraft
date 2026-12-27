#include "updraft/uds/Interpreter.h"

#include "FlowChain.h"
#include "Prerequisites.h"
#include "Replayer.h"
#include "Session.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/OpSpec.h"
#include "updraft/uds/OpTable.h"
#include "updraft/uds/RequirementStatus.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"

#include <algorithm>
#include <set>
#include <tuple>

namespace updraft::uds
{

using namespace internal;

std::vector<std::string> Interpreter::missingImplementations(const OpRegistry* ops)
{
    const OpRegistry& reg = ops ? *ops : OpRegistry::shared();
    std::vector<std::string> missing;

    for (const OpSpec& s : OpTable::all())
    {
        if (!reg.find(s.name))
        {
            missing.push_back(s.name);
        }
    }

    return missing;
}

std::string Interpreter::defaultInstallDir(const Program& program, const RunOptions& opt, std::string* err)
{
    Session s(program, opt, opt.mode);

    std::string e;
    if (!s.machine.resolveInstDir(&e))
    {
        if (err)
        {
            *err = e;
        }

        return {};
    }

    return s.machine.env.var("INSTDIR");
}

// Options for a call that only reads: a dry run (a stray mutating op is skipped), nothing to undo, no fault
// injection, and headless so it never blocks on a dialog.
RunOptions Interpreter::readOnly(const RunOptions& options)
{
    RunOptions o = options;
    o.journalSink = nullptr;
    o.dryRun = true;
    o.host = nullptr;
    o.fault = {};
    return o;
}

std::string Interpreter::checkPage(const Program& program, const RunOptions& options, const std::string& function)
{
    const RunOptions o = readOnly(options);
    Session s(program, o, o.mode);

    std::string err;
    if (!s.prepare(o, &err))
    {
        return err;
    }

    if (program.functionIndex(function) < 0)
    {
        return "undefined validate function '" + function + "'";
    }

    const Flow f = s.machine.runCallback(function);
    if (f == Flow::Next)
    {
        return {};
    }

    return s.machine.error.empty() ? "refused by " + function : s.machine.error;
}

std::vector<RequirementStatus> Interpreter::checkRequirements(const Program& program, const RunOptions& options,
                                                              std::string* err)
{
    const RunOptions o = readOnly(options);
    Session s(program, o, o.mode);

    std::string e;
    if (!s.prepare(o, &e))
    {
        if (err)
        {
            *err = e;
        }

        return {};
    }

    return evaluateRequirements(s.machine);
}

std::string Interpreter::expandText(const Program& program, const RunOptions& options, const std::string& text,
                                    std::string* err)
{
    if (text.find('$') == std::string::npos)
    {
        return text;
    }

    const RunOptions o = readOnly(options);
    Session s(program, o, o.mode);
    std::string e;

    if (!s.prepare(o, &e))
    {
        if (err)
        {
            *err = e;
        }

        return text;
    }

    const auto v = s.machine.expand(text, &e);

    if (!v)
    {
        if (err)
        {
            *err = e;
        }

        return text;
    }

    return *v;
}

std::string Interpreter::hostOsName()
{
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__HAIKU__)
    return "haiku";
#else
    return "linux";
#endif
}

RunResult Interpreter::run(const Program& program, const RunOptions& opt)
{
    if (!opt.allowForeignTarget)
    {
        const std::string os = program.os();
        if (!os.empty() && os != hostOsName())
        {
            RunResult r;
            r.error = "script was compiled for '" + program.target + "' and cannot run on " + hostOsName();
            return r;
        }
    }

    const auto body = [&](Session& s)
    {
        Machine& m = s.machine;
        int est = 0; // for progress

        for (const SectionIR& sec : program.sections)
        {
            if (sectionSelected(sec, opt))
            {
                est += Machine::countOps(sec.code);
            }
        }

        for (const Function& f : program.functions)
        {
            if (f.name.starts_with('.'))
            {
                est += Machine::countOps(f.code);
            }
        }

        m.opEstimate = std::max(1, est);

        FlowChain c;
        c.step(ensureRequirements(m)); // nothing is installed when the machine cannot run the program
        c.step(m.runCallback(".onInit"));

        if (c.ok() && opt.mode == "upgrade")
        {
            c.step(m.runCallback(".onUpgrade"));
        }

        if (c.ok() && opt.mode == "downgrade")
        {
            c.step(m.runCallback(".onDowngrade"));
        }

        for (const SectionIR& sec : program.sections)
        {
            if (!c.ok())
            {
                break;
            }

            if (!sectionSelected(sec, opt))
            {
                continue;
            }

            m.detail("Section: " + sec.name);
            m.env.currentSection = sectionKey(sec);
            const Flow f = m.runCode(sec.code, 0);
            m.env.currentSection.clear();
            c.step(f == Flow::Return ? Flow::Next : f);
        }

        if (c.ok())
        {
            c.step(m.runCallback(".onInstSuccess"));
        }

        return c.flow;
    };

    return runSession(program, opt, opt.mode, ".onInstFailed", body);
}

namespace
{

using Warnings = std::vector<std::string>;

// Runs one entry with the same progress / fault-injection bookkeeping as a script op.
Flow replayOne(Machine& m, const Replayer& r, const InstallLogEntry& e, int index, int total)
{
    m.env.opIndex = m.opCounter++;
    m.progress(index, total, e.kind + ' ' + e.target);
    bool crash = false;
    Warnings warnings;
    r.fn(m.env, e, warnings, crash);
    m.warnings.insert(m.warnings.end(), warnings.begin(), warnings.end());

    if (crash || m.opt.fault.crashAtOp == m.env.opIndex)
    {
        return Flow::Crash;
    }

    if (m.opt.fault.failAtOp == m.env.opIndex)
    {
        m.error = "injected failure after op " + std::to_string(m.env.opIndex);
        return Flow::Fail;
    }

    return Flow::Next;
}

// Removes `entries` the way uninstall does: last installed first, directories (deferred kinds) after everything else,
// deepest first. Failures to remove are warnings.
Flow replayEntries(Session& s, const InstallLog& entries, int* n, int total)
{
    Machine& m = s.machine;
    // the op modules register their replayers ("reg", "service", ...) as the shared registry is built: an uninstall in
    // a process that ran no op yet has to build it first
    (void)OpRegistry::shared();
    FlowChain c;
    InstallLog deferred;

    for (int i = int(entries.size()) - 1; i >= 0 && c.ok(); --i)
    {
        const InstallLogEntry& e = entries[i];

        if (s.host.cancelled())
        {
            m.error = "cancelled";
            c.step(Flow::Cancel);
            break;
        }

        const auto it = Replayer::replayers().find(e.kind);

        if (it == Replayer::replayers().end())
        {
            m.warnings.push_back("unknown install-log entry kind '" + e.kind + "' skipped");
            continue;
        }

        if (it->second.deferred)
        {
            deferred.push_back(e);
            continue;
        }

        c.step(replayOne(m, it->second, e, (*n)++, total));
    }

    const auto isBefore = [](const InstallLogEntry& a, const InstallLogEntry& b)
    {
        return a.target.size() > b.target.size();
    };

    std::sort(deferred.begin(), deferred.end(), isBefore);

    std::set<std::tuple<std::string, std::string, std::string>> seen;
    for (const InstallLogEntry& e : deferred)
    {
        if (!c.ok())
        {
            break;
        }

        if (!seen.insert({ e.kind, e.target, e.meta }).second)
        {
            continue;
        }

        c.step(replayOne(m, Replayer::replayers().at(e.kind), e, (*n)++, total));
    }

    return c.flow;
}

}

RunResult Interpreter::uninstall(const Program& program, const InstallLog& log, const RunOptions& optIn)
{
    RunOptions opt = optIn;
    opt.mode = "uninstall";

    const auto body = [&](Session& s)
    {
        Machine& m = s.machine;
        m.opEstimate = std::max<int>(1, int(log.size()));

        FlowChain c;
        c.step(m.runCallback("un.onInit"));

        if (c.ok())
        {
            c.step(m.runCallback("un.onUninstall"));
        }

        // Automatic removal driven by the install log. Failures are warnings: an uninstaller removes as much
        // as it can rather than aborting half way.
        int n = 0;
        if (c.ok())
        {
            c.step(replayEntries(s, log, &n, int(log.size())));
        }

        if (c.ok())
        {
            c.step(m.runCallback("un.onUninstSuccess"));
        }

        return c.flow;
    };

    RunResult result = runSession(program, opt, "uninstall", {}, body);
    result.installLog.clear(); // an uninstall leaves nothing installed; ops run by un.* callbacks must not be persisted
    return result;
}

RunResult Interpreter::modify(const Program& program, const InstallLog& log, const std::vector<std::string>& remove,
                              const std::vector<std::string>& add, const RunOptions& optIn)
{
    RunOptions opt = optIn;
    opt.mode = "modify";
    opt.selectionGiven = true;
    opt.selectedSections = add; // sectionSelected() for the sections that run
    InstallLog kept;
    const auto body = [&](Session& s)
    {
        Machine& m = s.machine;
        int est = 0;

        for (const SectionIR& sec : program.sections)
        {
            if (sectionNamedIn(add, sec))
            {
                est += Machine::countOps(sec.code);
            }
        }

        m.opEstimate = std::max<int>(1, est + int(log.size()));
        kept = log;

        FlowChain c;
        c.step(ensureRequirements(m));
        c.step(m.runCallback(".onInit"));

        int n = 0;
        for (int i = int(program.sections.size()) - 1; i >= 0 && c.ok(); --i)
        {
            const SectionIR& sec = program.sections[i];

            if (!sectionNamedIn(remove, sec) || sec.required)
            {
                continue;
            }

            const std::string key = sectionKey(sec);
            m.detail("Removing section: " + sec.name);

            if (program.functionIndex("un." + key) >= 0)
            {
                c.step(m.runCallback("un." + key));
            }

            InstallLog mine;
            InstallLog rest;

            for (const InstallLogEntry& e : kept)
            {
                (base::Text::equalsIgnoreCase(e.section, key) ? mine : rest).push_back(e);
            }

            if (c.ok())
            {
                c.step(replayEntries(s, mine, &n, m.opEstimate));
            }

            // a folder another section still uses stays in place; it stays in the log too, so uninstall removes it
            // later
            for (InstallLogEntry e : mine)
            {
                if ((e.kind == "dir" || e.kind == "pending_delete") && Files::existsAny(e.target))
                {
                    e.section.clear();
                    rest.push_back(e);
                }
            }

            kept = rest;
        }

        for (const SectionIR& sec : program.sections)
        {
            if (!c.ok())
            {
                break;
            }

            if (!sectionNamedIn(add, sec))
            {
                continue;
            }

            m.detail("Section: " + sec.name);
            m.env.currentSection = sectionKey(sec);
            const Flow f = m.runCode(sec.code, 0);
            m.env.currentSection.clear();
            c.step(f == Flow::Return ? Flow::Next : f);
        }

        if (c.ok())
        {
            c.step(m.runCallback(".onModifySuccess"));
        }

        return c.flow;
    };

    RunResult result = runSession(program, opt, "modify", ".onInstFailed", body);

    if (result.ok)
    {
        InstallLog merged = kept;
        merged.insert(merged.end(), result.installLog.begin(), result.installLog.end());
        result.installLog = merged;
    }

    return result;
}

} // namespace updraft::uds
