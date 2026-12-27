#include "Session.h"
#include "updraft/uds/Files.h"
#include "Prerequisites.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

namespace updraft::uds
{

using namespace internal;

namespace
{

struct Replayer
{
    LogReplayFn fn;
    bool deferred = false;
};

using Warnings = std::vector<std::string>;

void replayFile(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    OpOutcome out;
    std::string err;

    if (removePathJournaled(env, "Uninstall", e.target, &err, &out))
    {
        return;
    }

    if (out.crash)
    {
        crash = true;
    }
    else
    {
        warnings.push_back("could not remove " + e.target + ": " + err);
    }
}

// Leftovers of locked files that were moved aside: delete now, else at the next restart.
void replayPendingDelete(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool&)
{
    if (!Files::existsAny(e.target))
    {
        return;
    }

    if (!env.isBusy(e.target) && Files::removeFileOrLink(e.target))
    {
        return;
    }

    Files::deleteAtReboot(e.target);
    env.setVar("REBOOT_REQUIRED", "1");
    warnings.push_back(e.target + " is still in use; it will be removed after a restart");
}

void replayDir(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    bool nonEmpty = false;
    OpOutcome out;
    std::string err;
    if (!removeEmptyDirJournaled(env, e.target, &nonEmpty, &err, &out))
    {
        if (out.crash)
        {
            crash = true;
        }
        else
        {
            warnings.push_back("could not remove directory " + e.target + ": " + err);
        }
    }
    else if (nonEmpty && Files::onlyParkedFiles(e.target))
    {
        Files::deleteAtReboot(e.target); // after the files in it, which were listed before it
        warnings.push_back(e.target + " holds only files still in use; it will be removed after a restart");
    }
    else if (nonEmpty)
    {
        warnings.push_back("left " + e.target +
                           " in place (it contains files that were not installed by this package)");
    }
}

void replayEnvPath(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    std::string err;
    if (!envPathChange(env, "remove", e.meta, e.target, &err) && !(crash = env.crashed))
    {
        warnings.push_back("could not undo PATH entry " + e.target + ": " + err);
    }
}

void replayEnvVar(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    std::string err;
    if (!envVarChange(env, false, e.meta, e.target, {}, &err) && !(crash = env.crashed))
    {
        warnings.push_back("could not remove variable " + e.target + ": " + err);
    }
}

std::map<std::string, Replayer>& replayers()
{
    static std::map<std::string, Replayer> r =
    {
        {
            "file",
            { replayFile, false }
        },
        {
            "symlink",
            { replayFile, false }
        },
        {
            "pending_delete",
            { replayPendingDelete, false }
        },
        {
            "dir",
            { replayDir, true }
        },
        {
            "envpath",
            { replayEnvPath, false }
        },
        {
            "envvar",
            { replayEnvVar, false }
        },
    };

    return r;
}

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

        const auto it = replayers().find(e.kind);

        if (it == replayers().end())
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

    std::sort(deferred.begin(), deferred.end(),
              [](const InstallLogEntry& a, const InstallLogEntry& b)
              {
                  return a.target.size() > b.target.size();
              });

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

        c.step(replayOne(m, replayers().at(e.kind), e, (*n)++, total));
    }

    return c.flow;
}

} // namespace

void registerLogReplayer(const std::string& kind, LogReplayFn fn, bool deferred)
{
    replayers()[kind] = { std::move(fn), deferred };
}

RunResult Interpreter::uninstall(const Program& program, const InstallLog& log, const RunOptions& optIn)
{
    RunOptions opt = optIn;
    opt.mode = "uninstall";

    RunResult result = runSession(program, opt, "uninstall", {},
                                  [&](Session& s)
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
                                  });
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
    RunResult result =
        runSession(program, opt, "modify", ".onInstFailed",
                   [&](Session& s)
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

                           // a folder another section still uses stays in place; it stays in the log too, so uninstall removes it later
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
                   });

    if (result.ok)
    {
        InstallLog merged = kept;
        merged.insert(merged.end(), result.installLog.begin(), result.installLog.end());
        result.installLog = merged;
    }

    return result;
}

} // namespace updraft::uds
