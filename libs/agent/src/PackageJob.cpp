#include "updraft/agent/PackageJob.h"

#include "updraft/agent/HyperVHost.h"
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
    base::Process::Options q;
    q.timeoutMs = 60000;
    q.mergeStderr = false;
    q.discardStderr = true;
#ifndef _WIN32
    q.workingDir = "/";
#endif
    return q;
}

base::Environment PackageJob::macEnvironment()
{
    base::Environment env; // plain English output, which is what is read
    env.insert("PATH", "/usr/bin:/bin:/usr/sbin:/sbin");
    env.insert("LC_ALL", "C");
    return env;
}

PackageJob::Step PackageJob::exec(const PackageManager::Argv& argv, const Options& o, OutputChunker* out)
{
    const std::string program = PackageManager::find(argv.at(0), PackageManager::toolDirs(o.kind, o.dirs));

    if (program.empty())
    {
        return { {}, true, {}, {} };
    }

    out->add("out", shown(argv));
    return execute(program, { argv.begin() + 1, argv.end() }, PackageManager::environment(o.kind), o, out);
}

PackageJob::Step PackageJob::execute(const std::string& program, const std::vector<std::string>& args,
                                     const base::Environment& env, const Options& o, OutputChunker* out)
{
    Step s;
    base::Process::Options p;
    p.timeoutMs = o.timeoutMs;
    p.mergeStderr = false;
    p.captureStderr = true;
#ifndef _WIN32
    p.workingDir = "/"; // dnf and zypper take a name ending .rpm as a file: never one in the agent's folder
#endif
    p.environment = env;
    p.cancelled = [&]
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

    p.onOutput = [&](std::string_view d)
    {
        out->add("out", d);
        keep(&s.outputTail, d, 256 * 1024);
    };

    p.onErrorOutput = [&](std::string_view d)
    {
        out->add("err", d);
        keep(&s.errorTail, d, 8192);
    };

    s.outcome = base::Process::run(program, args, p);
    return s;
}

// The tool's own failure, named: a lock held by another install, a timeout, a cancel, or its exit code.
bool PackageJob::failed(const Step& s, PackageManager::Kind kind, Result* r)
{
    const base::Process::Outcome& x = s.outcome;

    if (s.missingTool || !x.started)
    {
        *r =
        {
            "failed",
            "start",
            s.missingTool ? "the package manager's tool is not installed" : x.error,
            {},
            r->seq
        };

        return true;
    }

    if (x.cancelled)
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

    if (x.timedOut)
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

    if (PackageManager::succeeded(kind, x.exitCode) && !x.crashed)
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
        "exit " + std::to_string(x.exitCode),
        {},
        r->seq
    };

    return true;
}

PackageJob::Result PackageJob::run(const fleet::Packages& asked, const Options& o)
{
    Result r
    {
        "applied",
        "",
        "",
        {},
        0
    };

    OutputChunker out(o.output);
    std::map<std::string, std::string> before;
    const auto finish = [&]
    {
        if (r.outcome != "applied")
        {
            out.add("err", "-- " + r.code + (r.detail.empty() ? "" : ": " + r.detail) + "\n");
        }

        out.finish();
        r.seq = out.seq();
        r.before = before;
        return r;
    };

    using Op = fleet::Packages::Op;

    if (asked.op == Op::HoldUpdates || asked.op == Op::ReleaseUpdates)
    {
        holdOnWindows(asked, o, &out, &r);
        return finish();
    }

    if (asked.op == Op::SystemUpdate && o.os != OsUpdates::Os::Linux)
    {
        if (o.os == OsUpdates::Os::Mac)
        {
            updateMac(o, &out, &r);
        }
        else
        {
            updateWindows(asked, o, &out, &r);
        }

        return finish();
    }

    const bool upgrade = asked.op == Op::Upgrade || asked.op == Op::SystemUpdate;
    const fleet::Packages packages = upgrade ? onlyInstalled(asked, o, &out, &r) : asked;

    if (upgrade && !asked.packages.empty() && packages.packages.empty())
    {
        return finish(); // none of them is here: nothing to update
    }

    if (asked.op == Op::Remove)
    {
        for (const auto& ref : asked.packages)
        {
            before[ref.name] = installed(o.kind, ref.name, o.dirs).value_or("");
        }
    }

    std::vector<PackageManager::Argv> steps;

    if (o.refreshFirst || asked.op == Op::Refresh || upgrade)
    {
        steps.push_back(PackageManager::refresh(o.kind));
    }

    if (asked.op == Op::Install)
    {
        steps.push_back(PackageManager::install(o.kind, packages.packages, o.downgrade));
    }

    if (asked.op == Op::Remove)
    {
        steps.push_back(PackageManager::remove(o.kind, packages.packages));
    }

    const bool byName = upgrade && o.kind == PackageManager::Kind::Winget && !packages.packages.empty();

    if (upgrade && !byName)
    {
        steps.push_back(PackageManager::upgrade(o.kind, packages.packages));
    }

    for (const auto& argv : steps)
    {
        if (failed(exec(argv, o, &out), o.kind, &r))
        {
            return finish();
        }
    }

    if (byName)
    {
        upgradeByWinget(packages, o, &out, &r);
    }

    if (r.outcome != "applied")
    {
        return finish();
    }

    verify(packages, o, &r);

    for (const auto& [name, v] : r.versions)
    {
        out.add("out", name + ": " + (v.empty() ? "not installed" : v) + "\n");
    }

    if (upgrade && asked.packages.empty())
    {
        countWaiting(o, &out, &r);
    }

    if (r.outcome == "applied")
    {
        healthCheck(o, &out, &r);
    }

    return finish();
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
        const auto v = installed(o.kind, ref.name, o.dirs);
        if (!v || !v->empty())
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
        const Step s = exec(PackageManager::upgrade(o.kind, { ref }), o, out);
        const auto says = s.outcome.started && !s.outcome.crashed ? PackageManager::wingetSays(s.outcome.exitCode)
                                                                  : PackageManager::WingetSays::Other;
        if (says == PackageManager::WingetSays::Other && failed(s, o.kind, r))
        {
            return;
        }
    }
}

std::optional<std::vector<OsUpdates::MacItem>> PackageJob::macWaiting(const std::string& program, const Options& o,
                                                                      OutputChunker* out, Result* r)
{
    out->add("out", shown({ "softwareupdate", "--list" }));
    const Step s = execute(program, { "--list" }, macEnvironment(), o, out);

    if (failed(s, o.kind, r))
    {
        return std::nullopt;
    }

    const auto items =
        OsUpdates::macList(s.outputTail + "\n" + s.errorTail); // "No new software" goes to the error output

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
void PackageJob::updateMac(const Options& o, OutputChunker* out, Result* r)
{
    const std::string program =
        PackageManager::find("softwareupdate", o.dirs.empty() ? std::vector<std::string>{ "/usr/sbin" } : o.dirs);

    if (program.empty())
    {
        *r =
        {
            "failed",
            "start",
            "softwareupdate is not installed",
            {},
            0
        };

        return;
    }

    auto items = macWaiting(program, o, out, r);

    if (!items)
    {
        return;
    }

    std::vector<std::string> args = { "--install" };

    for (const auto& i : *items)
    {
        if (!i.restart)
        {
            args.push_back(i.label);
        }
    }

    const std::size_t asked = args.size() - 1;

    if (asked > 0)
    {
        out->add("out", "$ softwareupdate " + Text::join(args, " ") + "\n");

        if (failed(execute(program, args, macEnvironment(), o, out), o.kind, r))
        {
            return;
        }

        items = macWaiting(program, o, out, r); // what is still listed was not installed, whatever the tool said

        if (!items)
        {
            return;
        }
    }

    std::vector<std::string> restart;
    std::vector<std::string> missing;

    for (const auto& i : *items)
    {
        const bool wanted = std::find(args.begin() + 1, args.end(), i.label) != args.end();
        if (i.restart)
        {
            restart.push_back(i.title);
        }
        else if (wanted)
        {
            missing.push_back(i.title);
        }
    }

    r->detail = "installed " + std::to_string(asked - missing.size()) + " update(s)";

    if (!missing.empty())
    {
        *r =
        {
            "failed",
            "missing",
            r->detail + "; still waiting: " + Text::join(missing, ", "),
            {},
            0
        };
    }
    else if (!restart.empty())
    {
        *r =
        {
            "failed",
            "restart-needed",
            r->detail + "; somebody at this Mac has to install: " + Text::join(restart, ", "),
            {},
            0
        };
    }
    else
    {
        out->add("out", r->detail + "\n");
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

    const Step s = execute(program, OsUpdates::powerShellArgs(script), env, o, out);

    if (failed(s, o.kind, r))
    {
        return std::nullopt;
    }

    return Text::trimmed(s.outputTail);
}

void PackageJob::updateWindows(const fleet::Packages& p, const Options& o, OutputChunker* out, Result* r)
{
    std::vector<std::string> only;

    for (const auto& ref : p.packages)
    {
        only.push_back(ref.name);
    }

    auto values = o.windows;
    values["ONLY"] = Text::join(only, ";");
    out->add("out", "Windows Update: looking for updates\n");
    const auto said = windowsSays(OsUpdates::kWindowsInstall, values, o, out, r);

    if (!said)
    {
        return;
    }

    if (said->ends_with("updraft-busy"))
    {
        *r =
        {
            "failed",
            "locked",
            "Windows is installing something else",
            {},
            0
        };

        return;
    }

    if (said->ends_with("updraft-restart-first"))
    {
        *r =
        {
            "failed",
            "restart-needed",
            "Windows has to restart before it installs anything more",
            {},
            0
        };

        return;
    }

    const auto w = OsUpdates::windowsResult(*said);

    if (!w)
    {
        *r =
        {
            "failed",
            "output",
            "Windows Update's answer was not understood",
            {},
            0
        };

        return;
    }

    r->detail = "installed " + std::to_string(w->installed) + ", failed " + std::to_string(w->failed) + ", left " +
                std::to_string(w->left) + (w->missing > 0 ? ", not offered " + std::to_string(w->missing) : "") +
                (w->restart ? "; Windows finishes at its next restart" : "");

    if (w->failed > 0)
    {
        *r =
        {
            "failed",
            "exit",
            r->detail,
            {},
            0
        };
    }
    else if (!only.empty() && w->left + w->missing > 0)
    {
        *r =
        {
            "failed",
            "not-offered",
            r->detail,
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

    const auto h = OsUpdates::windowsHolds(*said);

    if (!h)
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
    r->detail =
        "held " + std::to_string(h->held) + ", not offered yet " + std::to_string(h->waiting) + ", pause: " + h->pause;

    if (all && h->pause != "set")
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
    else if (h->failed > 0)
    {
        *r =
        {
            "failed",
            "exit",
            r->detail + "; Windows refused " + std::to_string(h->failed),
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
        base::Process::Options q = quiet();
        q.environment = PackageManager::environment(o.kind);

        const auto x = base::Process::run(program, { argv.begin() + 1, argv.end() }, q);
        if (x.started && !x.timedOut && !x.crashed)
        {
            n = PackageManager::waitingFrom(o.kind, x.output, x.exitCode);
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

    base::Process::Options p;
    p.timeoutMs = o.healthCheckTimeoutMs;
    p.discardOutput = true;
    p.cancelled = [&]
    {
        return o.cancel && o.cancel->load();
    };

    const auto x = base::Process::run(o.healthCheck.front(), { o.healthCheck.begin() + 1, o.healthCheck.end() }, p);

    if (x.ok())
    {
        return out->add("out", "health check passed\n");
    }

    const std::string why = !x.started   ? std::string("could not start")
                            : x.timedOut ? std::string("timed out")
                            : x.crashed  ? std::string("crashed")
                                         : "exit " + std::to_string(x.exitCode);
    out->add("err", "health check failed: " + why + "\n");
    *r = { "failed", "health", "health check failed (" + why + ")", r->versions, r->seq };
}

// What is installed now decides the outcome, not what the tool printed: an install must leave the version asked for
// (or any, when none was named), a removal nothing.
void PackageJob::verify(const fleet::Packages& p, const Options& o, Result* r)
{
    for (const fleet::PackageRef& ref : p.packages)
    {
        const auto v = installed(o.kind, ref.name, o.dirs);
        r->versions[ref.name] = v.value_or("unknown");

        if (!v)
        {
            continue; // the tool cannot say (winget): its exit code stands
        }

        // an updated package is still here; whether it is the newest only its tool knows
        const bool ok = p.op == fleet::Packages::Op::Remove
                            ? v->empty()
                            : !v->empty() && (ref.version.empty() || PackageManager::sameVersion(*v, ref.version));
        if (!ok && r->outcome == "applied")
        {
            *r =
            {
                "failed", "missing", ref.name + (v->empty() ? " is not installed" : " is at " + *v), r->versions, r->seq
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

    base::Process::Options q = quiet();
    q.environment = PackageManager::environment(kind);
    const auto x = base::Process::run(program, { argv.begin() + 1, argv.end() }, q);

    if (!x.started || x.timedOut || x.crashed)
    {
        return std::nullopt;
    }

    return PackageManager::versionFrom(kind, x.output, x.exitCode, name);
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
        const auto c = PackageManager::compareNumbers(a, b);
        return c ? std::optional(*c < 0) : std::nullopt;
    }

    const std::string program =
        argv.empty() ? std::string() : PackageManager::find(argv[0], PackageManager::toolDirs(kind, dirs));

    if (program.empty())
    {
        return std::nullopt;
    }

    base::Process::Options q = quiet();
    q.environment = PackageManager::environment(kind);
    const auto x = base::Process::run(program, { argv.begin() + 1, argv.end() }, q);
    const auto c = PackageManager::compareFrom(kind, x.output, x.started ? x.exitCode : -1);

    if (!c)
    {
        return std::nullopt;
    }

    return *c < 0;
}

} // namespace updraft::agent
