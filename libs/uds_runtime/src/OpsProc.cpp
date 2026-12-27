#include "BuiltinOps.h"

#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

#include <algorithm>
#include <climits>

namespace updraft::uds
{

using base::Process;
using base::Text;

namespace
{

constexpr std::int64_t kDefaultTimeoutMs = 10 * 60 * 1000;
constexpr std::size_t kMaxCapture = 1024 * 1024;

struct Command
{
    std::string program;
    std::vector<std::string> args;

    static bool split(const std::string& cmd, Command* out, std::string* err)
    {
        std::vector<std::string> parts = Process::splitCommand(cmd);

        if (parts.empty())
        {
            *err = "empty command";
            return false;
        }

        out->program = parts.front();
        out->args.assign(parts.begin() + 1, parts.end());
        return true;
    }
};

// Process runs for the script: where they start, how long they may take, and how their results read.
class Run
{
public:
    static std::string workDir(const OpEnv& env)
    {
        const std::string d = env.outDir();
        return !d.empty() && Files::isDir(d) ? d : std::string();
    }

    // Output as Qt read it into a variable: valid UTF-8, no leading byte order mark, no trailing line breaks.
    static std::string trimmedNewlines(std::string s)
    {
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
        {
            s.pop_back();
        }

        return Text::readUtf8(s);
    }

    static std::int64_t timeoutOf(const OpArgs& a)
    {
        std::int64_t t = 0;
        return Text::toInt64(a.flagValue("timeout"), &t) && t > 0 ? t : kDefaultTimeoutMs;
    }

    // The message has always been built with chained arguments, so a %N in the command takes the code.
    static OpOutcome exitedWith(const std::string& cmd, int code)
    {
        return OpOutcome::fail(Text::qtArg("'" + cmd + "' exited with code %2", std::to_string(code)));
    }

    // Runs to completion (or timeout / cancel). Output is only collected when `capture` is set; stderr is discarded.
    static OpOutcome process(OpEnv& env, const std::string& cmd, std::int64_t timeoutMs, bool capture, int* exitCode,
                             std::string* output)
    {
        Command c;

        std::string err;
        if (!Command::split(cmd, &c, &err))
        {
            return OpOutcome::fail(err);
        }

#ifndef _WIN32
        if (env.os == "windows")
        {
            std::replace(c.program.begin(), c.program.end(), '\\',
                         '/'); // a Windows script emulated in a sandbox on POSIX (tests)
        }
#endif

        const Process::Outcome r = Process::run(c.program, c.args, options(env, timeoutMs, capture));
        const std::string& p = c.program;

        if (!r.started)
        {
            return OpOutcome::fail("cannot start '" + p + "': " + Text::readUtf8(r.error));
        }

        if (r.outputTooLarge)
        {
            return OpOutcome::fail("output of '" + p + "' exceeds 1 MiB");
        }

        if (r.cancelled)
        {
            return OpOutcome::fail("cancelled");
        }

        if (r.timedOut)
        {
            return OpOutcome::fail("'" + p + "' timed out");
        }

        if (r.crashed)
        {
            return OpOutcome::fail("'" + p + "' crashed");
        }

        *exitCode = r.exitCode;

        if (output)
        {
            *output = trimmedNewlines(r.output);
        }

        return {};
    }

private:
    static Process::Options options(OpEnv& env, std::int64_t timeoutMs, bool capture)
    {
        Process::Options o;
        o.timeoutMs = int(std::min<std::int64_t>(timeoutMs, INT_MAX));
        o.discardOutput = !capture;
        o.mergeStderr = false;
        o.discardStderr = true;
        o.maxOutput = kMaxCapture;
        o.workingDir = workDir(env);
        o.cancelled = [&env]
        {
            return env.host.cancelled();
        };

        return o;
    }
};

OpOutcome opExec(OpEnv& env, const OpArgs& a)
{
    Command cmd;

    std::string err;
    if (!Command::split(a.a[0], &cmd, &err))
    {
        return OpOutcome::fail(err);
    }

    if (!env.record("Exec", { a.a[0] }, {}, true))
    {
        return env.abortOutcome();
    }

    std::string why;
    if (!Process::startDetached(cmd.program, cmd.args, Run::workDir(env), &why))
    {
        return OpOutcome::fail("cannot start '" + cmd.program + "'");
    }

    return {};
}

OpOutcome opExecWait(OpEnv& env, const OpArgs& a)
{
    if (!env.record("ExecWait", { a.a[0] }, {}, true))
    {
        return env.abortOutcome();
    }

    int code = 0;

    OpOutcome o = Run::process(env, a.a[0], Run::timeoutOf(a), false, &code, nullptr);
    if (!o.ok)
    {
        return o;
    }

    if (a.a.size() > 1 && !a.a[1].empty())
    {
        env.setVar(a.a[1], std::to_string(code));
    }
    else if (code != 0)
    {
        return Run::exitedWith(a.a[0], code);
    }

    return {};
}

OpOutcome opExecCapture(OpEnv& env, const OpArgs& a)
{
    if (!env.record("ExecCapture", { a.a[0] }, {}, true))
    {
        return env.abortOutcome();
    }

    int code = 0;
    std::string out;

    OpOutcome o = Run::process(env, a.a[0], Run::timeoutOf(a), true, &code, &out);
    if (!o.ok)
    {
        return o;
    }

    env.setVar(a.a[1], out);

    if (a.a.size() > 2 && !a.a[2].empty())
    {
        env.setVar(a.a[2], std::to_string(code));
    }
    else if (code != 0)
    {
        return Run::exitedWith(a.a[0], code);
    }

    return {};
}

// In a sandbox the folder variables name the sandbox's folders, so a script that builds paths from them (the agent's
// %ProgramData%\Updraft) stays inside it on every host.
bool sandboxFolder(const OpEnv& env, const std::string& name, std::string* value)
{
    if (env.sys.sysRoot.empty())
    {
        return false;
    }

    const SystemContext& s = env.sys;
    const std::pair<const char*, const std::string*> folders[] =
    {
        {
            "programdata",
            &s.programData
        },
        {
            "allusersprofile",
            &s.programData
        },
        {
            "appdata",
            &s.appData
        },
        {
            "localappdata",
            &s.localAppData
        },
        {
            "programfiles",
            &s.programFiles64
        },
        {
            "programw6432",
            &s.programFiles64
        },
        {
            "programfiles(x86)",
            &s.programFiles
        },
        {
            "userprofile",
            &s.home
        },
        {
            "home",
            &s.home
        },
        {
            "temp",
            &s.temp
        },
        {
            "tmp",
            &s.temp
        }
    };

    const std::string key = Text::lower(name);
    for (const auto& [n, v] : folders)
    {
        if (key == n)
        {
            *value = *v;
            return true;
        }
    }

    return false;
}

OpOutcome opReadEnvStr(OpEnv& env, const OpArgs& a)
{
    std::string value;
    const bool has = sandboxFolder(env, a.a[1], &value) || base::Platform::envVar(a.a[1], &value);
    env.setVar(a.a[0], Text::readUtf8(value));
    env.setVar("LASTERROR", has ? "0" : "1");
    return {};
}

} // namespace

void registerProcOps(OpRegistry& m)
{
    m.add("exec", opExec);
    m.add("execwait", opExecWait);
    m.add("execcapture", opExecCapture);
    m.add("readenvstr", opReadEnvStr);
}

} // namespace updraft::uds
