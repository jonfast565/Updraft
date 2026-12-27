#include "Run.h"

#include "Command.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/uds/OpEnv.h"

#include <algorithm>
#include <climits>

namespace updraft::uds
{

OpOutcome Run::process(OpEnv& env, const std::string& cmd, std::int64_t timeoutMs, bool capture, int* exitCode,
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

    const base::Process::Outcome r = base::Process::run(c.program, c.args, options(env, timeoutMs, capture));
    const std::string& p = c.program;

    if (!r.started)
    {
        return OpOutcome::fail("cannot start '" + p + "': " + base::Text::readUtf8(r.error));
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

base::Process::Options Run::options(OpEnv& env, std::int64_t timeoutMs, bool capture)
{
    base::Process::Options o;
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

} // namespace updraft::uds
