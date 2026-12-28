#include "BuiltinOps.h"
#include "Command.h"
#include "Run.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

#include <climits>
#include <span>

namespace updraft::uds
{

using base::Process;
using base::Text;

namespace
{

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

    OpOutcome outcome = Run::process(env, a.a[0], Run::timeoutOf(a), false, &code, nullptr);
    if (!outcome.ok)
    {
        return outcome;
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

    OpOutcome outcome = Run::process(env, a.a[0], Run::timeoutOf(a), true, &code, &out);
    if (!outcome.ok)
    {
        return outcome;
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

std::span<const SystemContext::Field> sandboxFolders()
{
    static constexpr SystemContext::Field all[] =
    {
        {
            "programdata",
            &SystemContext::programData
        },
        {
            "allusersprofile",
            &SystemContext::programData
        },
        {
            "appdata",
            &SystemContext::appData
        },
        {
            "localappdata",
            &SystemContext::localAppData
        },
        {
            "programfiles",
            &SystemContext::programFiles64
        },
        {
            "programw6432",
            &SystemContext::programFiles64
        },
        {
            "programfiles(x86)",
            &SystemContext::programFiles
        },
        {
            "userprofile",
            &SystemContext::home
        },
        {
            "home",
            &SystemContext::home
        },
        {
            "temp",
            &SystemContext::temp
        },
        {
            "tmp",
            &SystemContext::temp
        }
    };

    return all;
}

// In a sandbox the folder variables name the sandbox's folders, so a script that builds paths from them (the agent's
// %ProgramData%\Updraft) stays inside it on every host.
bool sandboxFolder(const OpEnv& env, const std::string& name, std::string* value)
{
    if (env.sys.sysRoot.empty())
    {
        return false;
    }

    const std::string key = Text::lower(name);
    for (const auto& [n, folder] : sandboxFolders())
    {
        if (key == n)
        {
            *value = env.sys.*folder;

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

}

void registerProcOps(OpRegistry& m)
{
    m.add("exec", opExec);
    m.add("execwait", opExecWait);
    m.add("execcapture", opExecCapture);
    m.add("readenvstr", opReadEnvStr);
}

} // namespace updraft::uds
