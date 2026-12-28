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
    Session session(program, opt, opt.mode);

    std::string text;
    if (!session.machine.resolveInstDir(&text))
    {
        if (err)
        {
            *err = text;
        }

        return {};
    }

    return session.machine.env.var("INSTDIR");
}

// Options for a call that only reads: a dry run (a stray mutating op is skipped), nothing to undo, no fault
// injection, and headless so it never blocks on a dialog.
RunOptions Interpreter::readOnly(const RunOptions& options)
{
    RunOptions runOptions = options;
    runOptions.journalSink = nullptr;
    runOptions.dryRun = true;
    runOptions.host = nullptr;
    runOptions.fault = {};

    return runOptions;
}

std::string Interpreter::checkPage(const Program& program, const RunOptions& options, const std::string& function)
{
    const RunOptions only = readOnly(options);
    Session session(program, only, only.mode);

    std::string err;
    if (!session.prepare(only, &err))
    {
        return err;
    }

    if (program.functionIndex(function) < 0)
    {
        return "undefined validate function '" + function + "'";
    }

    const Flow flow = session.machine.runCallback(function);
    if (flow == Flow::Next)
    {
        return {};
    }

    return session.machine.error.empty() ? "refused by " + function : session.machine.error;
}

std::vector<RequirementStatus> Interpreter::checkRequirements(const Program& program, const RunOptions& options,
                                                              std::string* err)
{
    const RunOptions only = readOnly(options);
    Session session(program, only, only.mode);

    std::string text;
    if (!session.prepare(only, &text))
    {
        if (err)
        {
            *err = text;
        }

        return {};
    }

    return evaluateRequirements(session.machine);
}

std::string Interpreter::expandText(const Program& program, const RunOptions& options, const std::string& text,
                                    std::string* err)
{
    if (text.find('$') == std::string::npos)
    {
        return text;
    }

    const RunOptions only = readOnly(options);
    Session session(program, only, only.mode);
    std::string otherText;

    if (!session.prepare(only, &otherText))
    {
        if (err)
        {
            *err = otherText;
        }

        return text;
    }

    const auto expanded = session.machine.expand(text, &otherText);

    if (!expanded)
    {
        if (err)
        {
            *err = otherText;
        }

        return text;
    }

    return *expanded;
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
            RunResult result;
            result.error = "script was compiled for '" + program.target + "' and cannot run on " + hostOsName();

            return result;
        }
    }

    const auto body = [&](Session& s)
    {
        Machine& machine = s.machine;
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

        machine.opEstimate = std::max(1, est);

        FlowChain chain;

        chain.step(ensureRequirements(machine)); // nothing is installed when the machine cannot run the program
        chain.step(machine.runCallback(".onInit"));

        if (chain.ok() && opt.mode == "upgrade")
        {
            chain.step(machine.runCallback(".onUpgrade"));
        }

        if (chain.ok() && opt.mode == "downgrade")
        {
            chain.step(machine.runCallback(".onDowngrade"));
        }

        for (const SectionIR& sec : program.sections)
        {
            if (!chain.ok())
            {
                break;
            }

            if (!sectionSelected(sec, opt))
            {
                continue;
            }

            machine.detail("Section: " + sec.name);
            machine.env.currentSection = sectionKey(sec);

            const Flow flow = machine.runCode(sec.code, 0);

            machine.env.currentSection.clear();
            chain.step(flow == Flow::Return ? Flow::Next : flow);
        }

        if (chain.ok())
        {
            chain.step(machine.runCallback(".onInstSuccess"));
        }

        return chain.flow;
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
    Machine& machine = s.machine;

    // the op modules register their replayers ("reg", "service", ...) as the shared registry is built: an uninstall in
    // a process that ran no op yet has to build it first
    (void)OpRegistry::shared();

    FlowChain chain;
    InstallLog deferred;

    for (int i = int(entries.size()) - 1; i >= 0 && chain.ok(); --i)
    {
        const InstallLogEntry& entry = entries[i];

        if (s.host.cancelled())
        {
            machine.error = "cancelled";
            chain.step(Flow::Cancel);
            break;
        }

        const auto it = Replayer::replayers().find(entry.kind);

        if (it == Replayer::replayers().end())
        {
            machine.warnings.push_back("unknown install-log entry kind '" + entry.kind + "' skipped");
            continue;
        }

        if (it->second.deferred)
        {
            deferred.push_back(entry);
            continue;
        }

        chain.step(replayOne(machine, it->second, entry, (*n)++, total));
    }

    const auto isBefore = [](const InstallLogEntry& a, const InstallLogEntry& b)
    {
        return a.target.size() > b.target.size();
    };

    std::sort(deferred.begin(), deferred.end(), isBefore);

    std::set<std::tuple<std::string, std::string, std::string>> seen;
    for (const InstallLogEntry& e : deferred)
    {
        if (!chain.ok())
        {
            break;
        }

        if (!seen.insert({ e.kind, e.target, e.meta }).second)
        {
            continue;
        }

        chain.step(replayOne(machine, Replayer::replayers().at(e.kind), e, (*n)++, total));
    }

    return chain.flow;
}

}

RunResult Interpreter::uninstall(const Program& program, const InstallLog& log, const RunOptions& optIn)
{
    RunOptions opt = optIn;
    opt.mode = "uninstall";

    const auto body = [&](Session& s)
    {
        Machine& machine = s.machine;
        machine.opEstimate = std::max<int>(1, int(log.size()));

        FlowChain chain;

        chain.step(machine.runCallback("un.onInit"));

        if (chain.ok())
        {
            chain.step(machine.runCallback("un.onUninstall"));
        }

        // Automatic removal driven by the install log. Failures are warnings: an uninstaller removes as much
        // as it can rather than aborting half way.
        int n = 0;
        if (chain.ok())
        {
            chain.step(replayEntries(s, log, &n, int(log.size())));
        }

        if (chain.ok())
        {
            chain.step(machine.runCallback("un.onUninstSuccess"));
        }

        return chain.flow;
    };

    RunResult result = runSession(program, opt, "uninstall", {}, body);

    result.installLog.clear(); // an uninstall leaves nothing installed; ops run by un.* callbacks must not be persisted
    return result;
}

void Interpreter::removeSection(Session& session, const SectionIR& section, InstallLog* kept, int* count,
                                FlowChain* chain)
{
    Machine& machine = session.machine;
    const std::string key = sectionKey(section);

    machine.detail("Removing section: " + section.name);

    if (machine.prog.functionIndex("un." + key) >= 0)
    {
        chain->step(machine.runCallback("un." + key));
    }

    InstallLog mine;
    InstallLog rest;

    for (const InstallLogEntry& entry : *kept)
    {
        (base::Text::equalsIgnoreCase(entry.section, key) ? mine : rest).push_back(entry);
    }

    if (chain->ok())
    {
        chain->step(replayEntries(session, mine, count, machine.opEstimate));
    }

    // a folder another section still uses stays in place; it stays in the log too, so uninstall removes it later
    for (InstallLogEntry entry : mine)
    {
        if ((entry.kind == "dir" || entry.kind == "pending_delete") && Files::existsAny(entry.target))
        {
            entry.section.clear();
            rest.push_back(entry);
        }
    }

    *kept = rest;
}

RunResult Interpreter::modify(const Program& program, const InstallLog& log, const std::vector<std::string>& remove,
                              const std::vector<std::string>& add, const RunOptions& optIn)
{
    RunOptions opt = optIn;
    opt.mode = "modify";
    opt.selectionGiven = true;
    opt.selectedSections = add; // sectionSelected() for the sections that run
    InstallLog kept;

    const auto body = [&](Session& session)
    {
        Machine& machine = session.machine;
        int estimate = 0;

        for (const SectionIR& section : program.sections)
        {
            if (sectionNamedIn(add, section))
            {
                estimate += Machine::countOps(section.code);
            }
        }

        machine.opEstimate = std::max<int>(1, estimate + int(log.size()));
        kept = log;

        FlowChain chain;

        chain.step(ensureRequirements(machine));
        chain.step(machine.runCallback(".onInit"));

        int removedCount = 0;
        for (int i = int(program.sections.size()) - 1; i >= 0 && chain.ok(); --i)
        {
            const SectionIR& section = program.sections[i];
            if (sectionNamedIn(remove, section) && !section.required)
            {
                removeSection(session, section, &kept, &removedCount, &chain);
            }
        }

        for (const SectionIR& section : program.sections)
        {
            if (!chain.ok())
            {
                break;
            }

            if (!sectionNamedIn(add, section))
            {
                continue;
            }

            machine.detail("Section: " + section.name);
            machine.env.currentSection = sectionKey(section);

            const Flow flow = machine.runCode(section.code, 0);

            machine.env.currentSection.clear();
            chain.step(flow == Flow::Return ? Flow::Next : flow);
        }

        if (chain.ok())
        {
            chain.step(machine.runCallback(".onModifySuccess"));
        }

        return chain.flow;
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
