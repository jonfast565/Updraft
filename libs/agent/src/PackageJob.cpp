#include "updraft/agent/PackageJob.h"

#include "updraft/agent/HyperVHost.h"
#include "updraft/agent/PackageHolds.h"
#include "updraft/agent/RemovalPreview.h"
#include "updraft/base/Result.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::agent
{

using base::Text;

std::string PackageJob::shown(const PackageManager::Argv& argv)
{
    return "$ " + Text::join(argv, " ") + "\n";
}

base::Process::Options PackageJob::quiet()
{
    base::Process::Options options;
    options.timeoutMs = 60000;
    options.mergeStderr = false;
    options.discardStderr = true;
#ifndef _WIN32
    options.workingDir = "/";
#endif

    return options;
}

base::Environment PackageJob::macEnvironment()
{
    base::Environment env; // plain English output, which is what is read

    env.insert("PATH", "/usr/bin:/bin:/usr/sbin:/sbin");
    env.insert("LC_ALL", "C");
    return env;
}

PackageJob::Step PackageJob::exec(const PackageManager::Argv& argv, const Options& o, OutputChunker* out,
                                  const std::string& answer)
{
    const std::string program = PackageManager::find(argv.at(0), PackageManager::toolDirs(o.kind, o.dirs));

    if (program.empty())
    {
        return { {}, true, {}, {} };
    }

    out->add("out", shown(argv));
    return execute(program, { argv.begin() + 1, argv.end() }, PackageManager::environment(o.kind), o, out, answer);
}

PackageJob::Step PackageJob::execute(const std::string& program, const std::vector<std::string>& args,
                                     const base::Environment& env, const Options& o, OutputChunker* out,
                                     const std::string& answer)
{
    static constexpr std::size_t kTail = 256 * 1024;
    Step step;
    base::Process::Options options;
    options.timeoutMs = o.timeoutMs;
    options.mergeStderr = false;
    options.captureStderr = true;
#ifndef _WIN32
    options.workingDir = "/"; // dnf and zypper take a name ending .rpm as a file: never one in the agent's folder
#endif
    options.environment = env;
    options.input = answer;
    options.maxOutput = answer.empty() ? 0 : kTail;

    options.cancelled = [&]
    {
        out->tick();
        return o.cancel && o.cancel->load();
    };

    const auto keep = [](std::string* tail, std::string_view d, std::size_t most)
    {
        tail->append(d);

        if (tail->size() > most)
        {
            tail->erase(0, tail->size() - most);
        }
    };

    options.onOutput = [&](std::string_view d)
    {
        out->add("out", d);
        keep(&step.outputTail, d, kTail);
    };

    options.onErrorOutput = [&](std::string_view d)
    {
        out->add("err", d);
        keep(&step.errorTail, d, 8192);
    };

    step.outcome = base::Process::run(program, args, options);
    return step;
}

// The tool's own failure, named: a lock held by another install, a timeout, a cancel, or its exit code.
bool PackageJob::failed(const Step& s, PackageManager::Kind kind, Result* r)
{
    const base::Process::Outcome& outcome = s.outcome;

    if (s.missingTool || !outcome.started)
    {
        *r =
        {
            "failed",
            "start",
            s.missingTool ? "the package manager's tool is not installed" : outcome.error,
            {},
            r->seq
        };

        return true;
    }

    if (outcome.cancelled)
    {
        *r =
        {
            "failed",
            "cancelled",
            "",
            {},
            r->seq
        };

        return true;
    }

    if (outcome.timedOut)
    {
        *r =
        {
            "failed",
            "timeout",
            "",
            {},
            r->seq
        };

        return true;
    }

    if (PackageManager::succeeded(kind, outcome.exitCode) && !outcome.crashed)
    {
        return false;
    }

    const std::string& all = s.errorTail;
    const bool lock = Text::contains(all, "Could not get lock") ||
                      Text::contains(all, "is locked by another process") ||
                      Text::contains(all, "System management is locked");
    *r =
    {
        "failed",
        lock ? "locked" : "exit",
        "exit " + std::to_string(outcome.exitCode),
        {},
        r->seq
    };

    return true;
}

PackageJob::Result PackageJob::run(const fleet::Packages& asked, const Options& options)
{
    Result result
    {
        "applied",
        "",
        "",
        {},
        0
    };

    OutputChunker out(options.output);
    Versions before;

    using Op = fleet::Packages::Op;

    const bool named = asked.op == Op::Install || asked.op == Op::Remove || asked.op == Op::Upgrade;
    if (named && !asked.packages.empty() && PackageHolds::can(options.kind))
    {
        withHolds(asked, options, &out, &result, &before);
    }
    else
    {
        perform(asked, options, &out, &result, &before);
    }

    if (result.outcome != "applied")
    {
        out.add("err", "-- " + result.code + (result.detail.empty() ? "" : ": " + result.detail) + "\n");
    }

    out.finish();
    result.seq = out.seq();
    result.before = before;
    return result;
}

// The agent's own holds would be in its way, so they go first and come back at the end, whatever became of the rest. A
// person's hold is respected.
void PackageJob::withHolds(const fleet::Packages& asked, const Options& options, OutputChunker* out, Result* result,
                           Versions* before)
{
    const PackageHolds holds(options.kind, options.dirs);
    const std::set<std::string> held = holds.now().value_or(std::set<std::string>());

    for (const fleet::PackageRef& ref : asked.packages)
    {
        if (held.contains(ref.name) && !options.ours.contains(ref.name))
        {
            result->outcome = "failed";
            result->code = "held-here";
            result->detail = ref.name;
            return;
        }
    }

    for (const fleet::PackageRef& ref : asked.packages)
    {
        if (held.contains(ref.name) && !(options.holdsOnly && options.pin.contains(ref.name)))
        {
            holds.lift(ref.name);
        }
    }

    if (!options.holdsOnly)
    {
        perform(asked, options, out, result, before);
    }

    for (const std::string& name : options.pin)
    {
        const std::string version = installed(options.kind, name, options.dirs).value_or("");
        const bool wanted = result->outcome == "applied" || held.contains(name);
        if (!version.empty() && wanted && options.ours.contains(name)) // one that isn't written down is nobody's
        {
            holds.set({ name, version });
        }
    }

    const auto now = holds.now();

    const auto isHeld = [&now](const std::string& name)
    {
        return now && now->contains(name);
    };

    if (options.holdsOnly && result->outcome == "applied" && !std::ranges::all_of(options.pin, isHeld))
    {
        result->outcome = "failed";
        result->code = "no-holds";
        result->detail = PackageHolds::needs(options.kind);
    }

    if (!now)
    {
        return;
    }

    result->held.emplace();

    for (const fleet::PackageRef& ref : asked.packages)
    {
        if (now->contains(ref.name))
        {
            result->held->insert(ref.name);
        }
    }
}

void PackageJob::perform(const fleet::Packages& asked, const Options& options, OutputChunker* out, Result* result,
                         Versions* before)
{
    using Op = fleet::Packages::Op;

    if (asked.op == Op::HoldUpdates || asked.op == Op::ReleaseUpdates)
    {
        return holdOnWindows(asked, options, out, result);
    }

    if (asked.op == Op::SystemUpdate && options.os != OsUpdates::Os::Linux)
    {
        return options.os == OsUpdates::Os::Mac ? updateMac(options, out, result)
                                                : updateWindows(asked, options, out, result);
    }

    const bool upgrade = asked.op == Op::Upgrade || asked.op == Op::SystemUpdate;
    const fleet::Packages packages = upgrade ? onlyInstalled(asked, options, out, result) : asked;

    if (upgrade && !asked.packages.empty() && packages.packages.empty())
    {
        return; // none of them is here: nothing to update
    }

    if (asked.op == Op::Remove)
    {
        for (const auto& ref : asked.packages)
        {
            (*before)[ref.name] = installed(options.kind, ref.name, options.dirs).value_or("");
        }

        if (!goesAlone(*before, options, out, result))
        {
            return;
        }
    }

    const bool byName = upgrade && options.kind == PackageManager::Kind::Winget && !packages.packages.empty();

    for (const auto& argv : steps(asked.op, packages, options, byName))
    {
        if (failed(exec(argv, options, out), options.kind, result))
        {
            return;
        }
    }

    if (byName)
    {
        upgradeByWinget(packages, options, out, result);
    }

    if (result->outcome != "applied")
    {
        return;
    }

    verify(packages, options, result);

    for (const auto& [name, version] : result->versions)
    {
        out->add("out", name + ": " + (version.empty() ? "not installed" : version) + "\n");
    }

    if (upgrade && asked.packages.empty())
    {
        countWaiting(options, out, result);
    }

    if (result->outcome == "applied")
    {
        healthCheck(options, out, result);
    }
}

// Whether nothing goes but what was asked for. What else would go is said by name: whoever wants that asks for it, too.
bool PackageJob::goesAlone(const Versions& asked, const Options& o, OutputChunker* out, Result* r)
{
    std::vector<std::string> here;

    for (const auto& [name, version] : asked)
    {
        if (!version.empty())
        {
            here.push_back(name);
        }
    }

    const auto argv = here.empty() ? PackageManager::Argv() : RemovalPreview::ask(o.kind, here);

    if (argv.empty())
    {
        return true; // nothing to remove, or brew and winget, which take nothing along
    }

    const Step step = exec(argv, o, out, RemovalPreview::answer(o.kind));

    const base::Process::Outcome& outcome = step.outcome;

    const bool ended = outcome.started && !outcome.timedOut && !outcome.cancelled && !outcome.crashed;
    if (!ended || (!outcome.outputTooLarge && !RemovalPreview::answered(o.kind, outcome.exitCode)))
    {
        failed(step, o.kind, r);
        return false;
    }

    const auto others = outcome.outputTooLarge
                            ? std::nullopt
                            : RemovalPreview::alongside(o.kind, step.outputTail, step.errorTail, here);

    if (others && others->empty())
    {
        return true;
    }

    r->outcome = "failed";
    r->code = others ? "takes-along" : "output";
    r->detail = others ? Text::join(std::vector<std::string>(others->begin(), others->end()), ", ")
                       : "what would go along was not understood, so nothing was removed";
    out->add("err", (others ? "Not removed, because these would go along: " : "") + r->detail + "\n");
    return false;
}

// byName: the packages are upgraded one by one after these (upgradeByWinget).
std::vector<PackageManager::Argv> PackageJob::steps(fleet::Packages::Op op, const fleet::Packages& packages,
                                                    const Options& options, bool byName)
{
    using Op = fleet::Packages::Op;
    const bool upgrade = op == Op::Upgrade || op == Op::SystemUpdate;
    std::vector<PackageManager::Argv> all;

    if (options.refreshFirst || op == Op::Refresh || upgrade)
    {
        all.push_back(PackageManager::refresh(options.kind));
    }

    if (op == Op::Install)
    {
        all.push_back(PackageManager::install(options.kind, packages.packages, options.downgrade));
    }

    if (op == Op::Remove)
    {
        all.push_back(PackageManager::remove(options.kind, packages.packages));
    }

    if (upgrade && !byName)
    {
        all.push_back(PackageManager::upgrade(options.kind, packages.packages));
    }

    return all;
}

// An update goes only to what is already here. What the tool cannot tell (winget) stays, and its own answer decides.
fleet::Packages PackageJob::onlyInstalled(const fleet::Packages& p, const Options& o, OutputChunker* out, Result* r)
{
    fleet::Packages here
    {
        p.op,
        {}
    };

    for (const fleet::PackageRef& ref : p.packages)
    {
        const auto currentInstalled = installed(o.kind, ref.name, o.dirs);
        if (!currentInstalled || !currentInstalled->empty())
        {
            here.packages.push_back(ref);
            continue;
        }

        r->versions[ref.name] = "";
        out->add("out", ref.name + ": not installed, so there is nothing to update\n");
    }

    return here;
}

void PackageJob::upgradeByWinget(const fleet::Packages& p, const Options& o, OutputChunker* out, Result* r)
{
    for (const fleet::PackageRef& ref : p.packages)
    {
        const Step step = exec(PackageManager::upgrade(o.kind, { ref }), o, out);
        const auto says = step.outcome.started && !step.outcome.crashed
                              ? PackageManager::wingetSays(step.outcome.exitCode)
                              : PackageManager::WingetSays::Other;
        if (says == PackageManager::WingetSays::Other && failed(step, o.kind, r))
        {
            return;
        }
    }
}

std::optional<std::vector<OsUpdates::MacItem>> PackageJob::macWaiting(const std::string& program, const Options& o,
                                                                      OutputChunker* out, Result* r)
{
    out->add("out", shown({ "softwareupdate", "--list" }));

    const Step step = execute(program, { "--list" }, macEnvironment(), o, out);

    if (failed(step, o.kind, r))
    {
        return std::nullopt;
    }

    const auto items =
        OsUpdates::macList(step.outputTail + "\n" + step.errorTail); // "No new software" goes to the error output

    if (!items)
    {
        *r =
        {
            "failed",
            "output",
            "softwareupdate's list was not understood",
            {},
            0
        };
    }

    return items;
}

// What needs no restart is installed. macOS itself is left: on Apple silicon it takes the password of somebody who owns
// the Mac, and the agent has none and asks for none.
void PackageJob::updateMac(const Options& options, OutputChunker* out, Result* result)
{
    const std::string program = PackageManager::find(
        "softwareupdate", options.dirs.empty() ? std::vector<std::string>{ "/usr/sbin" } : options.dirs);

    if (program.empty())
    {
        *result =
        {
            "failed",
            "start",
            "softwareupdate is not installed",
            {},
            0
        };

        return;
    }

    auto items = macWaiting(program, options, out, result);

    if (!items)
    {
        return;
    }

    std::vector<std::string> args = { "--install" };

    for (const auto& item : *items)
    {
        if (!item.restart)
        {
            args.push_back(item.label);
        }
    }

    if (args.size() > 1)
    {
        out->add("out", "$ softwareupdate " + Text::join(args, " ") + "\n");

        if (failed(execute(program, args, macEnvironment(), options, out), options.kind, result))
        {
            return;
        }

        items =
            macWaiting(program, options, out, result); // what is still listed was not installed, whatever the tool said

        if (!items)
        {
            return;
        }
    }

    tellMac(*items, args, out, result);
}

void PackageJob::tellMac(const std::vector<OsUpdates::MacItem>& items, const std::vector<std::string>& args,
                         OutputChunker* out, Result* result)
{
    const std::size_t asked = args.size() - 1; // the first says what to do
    std::vector<std::string> restart;
    std::vector<std::string> missing;

    for (const auto& item : items)
    {
        const bool wanted = std::find(args.begin() + 1, args.end(), item.label) != args.end();
        if (item.restart)
        {
            restart.push_back(item.title);
        }
        else if (wanted)
        {
            missing.push_back(item.title);
        }
    }

    result->detail = "installed " + std::to_string(asked - missing.size()) + " update(s)";

    if (!missing.empty())
    {
        *result =
        {
            "failed",
            "missing",
            result->detail + "; still waiting: " + Text::join(missing, ", "),
            {},
            0
        };
    }
    else if (!restart.empty())
    {
        *result =
        {
            "failed",
            "restart-needed",
            result->detail + "; somebody at this Mac has to install: " + Text::join(restart, ", "),
            {},
            0
        };
    }
    else
    {
        out->add("out", result->detail + "\n");
    }
}

// What a fixed script printed; nullopt when it did not run to its end (*r says why).
std::optional<std::string> PackageJob::windowsSays(const char* script, std::map<std::string, std::string> values,
                                                   const Options& o, OutputChunker* out, Result* r)
{
    const std::string program =
        o.dirs.empty() ? HyperVHost::defaultPowerShell() : PackageManager::find("powershell", o.dirs);

    if (program.empty())
    {
        *r =
        {
            "failed",
            "start",
            "PowerShell was not found",
            {},
            0
        };

        return std::nullopt;
    }

    base::Environment env = base::Environment::system();

    values.try_emplace("POLICY", OsUpdates::kWindowsPolicy);

    for (const auto& [name, value] : values)
    {
        env.insert("UPDRAFT_WU_" + name, value);
    }

    const Step step = execute(program, OsUpdates::powerShellArgs(script), env, o, out);

    if (failed(step, o.kind, r))
    {
        return std::nullopt;
    }

    return Text::trimmed(step.outputTail);
}

// What Windows Update did; nullopt when it did nothing, or its answer can't be read (*r says why).
std::optional<OsUpdates::WindowsResult> PackageJob::windowsDid(const std::string& said, Result* result)
{
    if (said.ends_with("updraft-busy"))
    {
        *result =
        {
            "failed",
            "locked",
            "Windows is installing something else",
            {},
            0
        };

        return std::nullopt;
    }

    if (said.ends_with("updraft-restart-first"))
    {
        *result =
        {
            "failed",
            "restart-needed",
            "Windows has to restart before it installs anything more",
            {},
            0
        };

        return std::nullopt;
    }

    const auto did = OsUpdates::windowsResult(said);

    if (!did)
    {
        *result =
        {
            "failed",
            "output",
            "Windows Update's answer was not understood",
            {},
            0
        };
    }

    return did;
}

void PackageJob::updateWindows(const fleet::Packages& packages, const Options& options, OutputChunker* out,
                               Result* result)
{
    std::vector<std::string> only;

    for (const auto& ref : packages.packages)
    {
        only.push_back(ref.name);
    }

    auto values = options.windows;
    values["ONLY"] = Text::join(only, ";");

    out->add("out", "Windows Update: looking for updates\n");

    const auto said = windowsSays(OsUpdates::kWindowsInstall, values, options, out, result);

    if (!said)
    {
        return;
    }

    const auto did = windowsDid(*said, result);

    if (!did)
    {
        return;
    }

    result->detail = "installed " + std::to_string(did->installed) + ", failed " + std::to_string(did->failed) +
                     ", left " + std::to_string(did->left) +
                     (did->missing > 0 ? ", not offered " + std::to_string(did->missing) : "") +
                     (did->restart ? "; Windows finishes at its next restart" : "");

    if (did->failed > 0)
    {
        *result =
        {
            "failed",
            "exit",
            result->detail,
            {},
            0
        };
    }
    else if (!only.empty() && did->left + did->missing > 0)
    {
        *result =
        {
            "failed",
            "not-offered",
            result->detail,
            {},
            0
        }; // asked for by number, and not here
    }
}

void PackageJob::holdOnWindows(const fleet::Packages& p, const Options& o, OutputChunker* out, Result* r)
{
    const auto said = windowsSays(OsUpdates::kWindowsHolds, o.windows, o, out, r);

    if (!said)
    {
        return;
    }

    const auto windowsHolds = OsUpdates::windowsHolds(*said);

    if (!windowsHolds)
    {
        *r =
        {
            "failed",
            "output",
            "the answer about held updates was not understood",
            {},
            0
        };

        return;
    }

    const bool all = p.op == fleet::Packages::Op::HoldUpdates && p.packages.empty();

    r->detail = "held " + std::to_string(windowsHolds->held) + ", not offered yet " +
                std::to_string(windowsHolds->waiting) + ", pause: " + windowsHolds->pause;

    if (all && windowsHolds->pause != "set")
    {
        *r =
        {
            "failed",
            "managed",
            "another policy already controls when this machine gets its updates",
            {},
            0
        };
    }
    else if (windowsHolds->failed > 0)
    {
        *r =
        {
            "failed",
            "exit",
            r->detail + "; Windows refused " + std::to_string(windowsHolds->failed),
            {},
            0
        };
    }
}

// Updates can stay behind for good reasons (held back, or handed out in stages), so they are counted, not judged.
void PackageJob::countWaiting(const Options& o, OutputChunker* out, Result* r)
{
    const auto argv = PackageManager::waiting(o.kind);
    const std::string program =
        argv.empty() ? std::string() : PackageManager::find(argv[0], PackageManager::toolDirs(o.kind, o.dirs));
    std::optional<int> n;

    if (!program.empty())
    {
        base::Process::Options options = quiet();
        options.environment = PackageManager::environment(o.kind);

        const auto result = base::Process::run(program, { argv.begin() + 1, argv.end() }, options);
        if (result.started && !result.timedOut && !result.crashed)
        {
            n = PackageManager::waitingFrom(o.kind, result.output, result.exitCode);
        }
    }

    r->detail = "updates still waiting: " + (n ? std::to_string(*n) : std::string("not known"));
    out->add("out", r->detail + "\n");
}

void PackageJob::healthCheck(const Options& o, OutputChunker* out, Result* r)
{
    if (o.healthCheck.empty())
    {
        return;
    }

    base::Process::Options options;
    options.timeoutMs = o.healthCheckTimeoutMs;
    options.discardOutput = true;

    options.cancelled = [&]
    {
        return o.cancel && o.cancel->load();
    };

    const auto result =
        base::Process::run(o.healthCheck.front(), { o.healthCheck.begin() + 1, o.healthCheck.end() }, options);

    if (result.ok())
    {
        return out->add("out", "health check passed\n");
    }

    const std::string why = !result.started   ? std::string("could not start")
                            : result.timedOut ? std::string("timed out")
                            : result.crashed  ? std::string("crashed")
                                              : "exit " + std::to_string(result.exitCode);

    out->add("err", "health check failed: " + why + "\n");

    *r = { "failed", "health", "health check failed (" + why + ")", r->versions, r->seq };
}

// What is installed now decides the outcome, not what the tool printed: an install must leave the version asked for
// (or any, when none was named), a removal nothing.
void PackageJob::verify(const fleet::Packages& p, const Options& o, Result* r)
{
    for (const fleet::PackageRef& ref : p.packages)
    {
        const auto currentInstalled = installed(o.kind, ref.name, o.dirs);

        r->versions[ref.name] = currentInstalled.value_or("unknown");

        if (!currentInstalled)
        {
            continue; // the tool cannot say (winget): its exit code stands
        }

        // an updated package is still here; whether it is the newest only its tool knows
        const bool ok = p.op == fleet::Packages::Op::Remove
                            ? currentInstalled->empty()
                            : !currentInstalled->empty() &&
                                  (ref.version.empty() || PackageManager::sameVersion(*currentInstalled, ref.version));
        if (!ok && r->outcome == "applied")
        {
            *r =
            {
                "failed", "missing",
                ref.name + (currentInstalled->empty() ? " is not installed" : " is at " + *currentInstalled),
                r->versions, r->seq
            };
        }
    }
}

std::optional<std::string> PackageJob::installed(PackageManager::Kind kind, const std::string& name,
                                                 const std::vector<std::string>& dirs)
{
    const auto argv = PackageManager::query(kind, name);
    const std::string program =
        argv.empty() ? std::string() : PackageManager::find(argv[0], PackageManager::toolDirs(kind, dirs));

    if (program.empty())
    {
        return std::nullopt;
    }

    base::Process::Options options = quiet();
    options.environment = PackageManager::environment(kind);
    const auto result = base::Process::run(program, { argv.begin() + 1, argv.end() }, options);

    if (!result.started || result.timedOut || result.crashed)
    {
        return std::nullopt;
    }

    return PackageManager::versionFrom(kind, result.output, result.exitCode, name);
}

std::optional<bool> PackageJob::older(PackageManager::Kind kind, const std::string& a, const std::string& b,
                                      const std::vector<std::string>& dirs)
{
    if (PackageManager::sameVersion(a, b))
    {
        return false;
    }

    if (PackageManager::lacksEpoch(kind, a, b))
    {
        return std::nullopt;
    }

    if (const auto epochs = PackageManager::compareEpochs(kind, a, b); epochs && *epochs != 0)
    {
        return *epochs < 0;
    }

    const auto argv =
        PackageManager::compare(kind, PackageManager::afterEpoch(kind, a), PackageManager::afterEpoch(kind, b));

    if (argv.empty())
    {
        const auto order = PackageManager::compareNumbers(a, b);

        return order ? std::optional(*order < 0) : std::nullopt;
    }

    const std::string program =
        argv.empty() ? std::string() : PackageManager::find(argv[0], PackageManager::toolDirs(kind, dirs));

    if (program.empty())
    {
        return std::nullopt;
    }

    base::Process::Options options = quiet();
    options.environment = PackageManager::environment(kind);
    const auto result = base::Process::run(program, { argv.begin() + 1, argv.end() }, options);
    const auto order = PackageManager::compareFrom(kind, result.output, result.started ? result.exitCode : -1);

    if (!order)
    {
        return std::nullopt;
    }

    return *order < 0;
}

} // namespace updraft::agent
