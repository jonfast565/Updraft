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
    Command command;

    std::string err;
    if (!Command::split(cmd, &command, &err))
    {
        return OpOutcome::fail(err);
    }

#ifndef _WIN32
    if (env.os == "windows")
    {
        std::replace(command.program.begin(), command.program.end(), '\\',
                     '/'); // a Windows script emulated in a sandbox on POSIX (tests)
    }
#endif

    const base::Process::Outcome r =
        base::Process::run(command.program, command.args, options(env, timeoutMs, capture));
    const std::string& program = command.program;

    if (!r.started)
    {
        return OpOutcome::fail("cannot start '" + program + "': " + base::Text::readUtf8(r.error));
    }

    if (r.outputTooLarge)
    {
        return OpOutcome::fail("output of '" + program + "' exceeds 1 MiB");
    }

    if (r.cancelled)
    {
        return OpOutcome::fail("cancelled");
    }

    if (r.timedOut)
    {
        return OpOutcome::fail("'" + program + "' timed out");
    }

    if (r.crashed)
    {
        return OpOutcome::fail("'" + program + "' crashed");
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
    base::Process::Options options;
    options.timeoutMs = int(std::min<std::int64_t>(timeoutMs, INT_MAX));
    options.discardOutput = !capture;
    options.mergeStderr = false;
    options.discardStderr = true;
    options.maxOutput = kMaxCapture;
    options.workingDir = workDir(env);

    options.cancelled = [&env]
    {
        return env.host.cancelled();
    };

    return options;
}

} // namespace updraft::uds
