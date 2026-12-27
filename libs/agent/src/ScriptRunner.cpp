#include "updraft/agent/ScriptRunner.h"

#include "updraft/agent/ExternalInstaller.h"
#include "updraft/agent/OutputChunker.h"
#include "updraft/agent/ScriptResult.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/ScriptLanguageDef.h"
#include "updraft/fleet/ScriptLanguages.h"

#include <algorithm>

namespace updraft::agent
{

using fleet::ScriptCheck;
using fleet::ScriptLanguages;

std::string ScriptRunner::fileName(const std::string& interpreter)
{
    const fleet::ScriptLanguageDef* def = ScriptLanguages::find(interpreter);
    return def ? def->fileName : "script";
}

std::string ScriptRunner::findInterpreter(const std::string& name, const std::string& os)
{
    return ScriptLanguages::locate(name, os);
}

std::vector<std::string> ScriptRunner::commandLine(const std::string& interpreter, const std::string& file,
                                                   const std::string& os)
{
    return ScriptLanguages::commandLine(interpreter, file, os);
}

std::string ScriptRunner::missing(const std::string& interpreter, const std::string& os)
{
    const fleet::ScriptLanguageDef* def = ScriptLanguages::find(interpreter);

    if (!def)
    {
        return "interpreter";
    }

    return ScriptLanguages::locate(interpreter, os).empty() ? def->missingCode : std::string();
}

ScriptResult ScriptRunner::run(const fleet::Script& script, const Options& options)
{
    ScriptResult result;
    const base::ScratchDir work; // owner-only, removed with everything in it when the run ends

    if (!work.isValid())
    {
        result.error = "cannot make a private folder for the script";
        return result;
    }

    const std::string file = base::Fs::utf8(base::Fs::path(work.path()) / fileName(script.interpreter));

    const std::string body = ScriptLanguages::fileBytes(script.interpreter, script.body);
    if (!base::Fs::writeFileAtomic(file, body, base::Fs::Access::Private, &result.error))
    {
        return result;
    }

    std::vector<std::string> line = commandLine(script.interpreter, file, options.os);

    if (line.empty())
    {
        result.error = "the " + script.interpreter + " interpreter is not installed";
        return result;
    }

    line.insert(line.end(), script.args.begin(), script.args.end());

    OutputChunker chunks(options);
    base::Process::Options otherOptions;
    otherOptions.timeoutMs = int(std::min<std::int64_t>(std::int64_t(script.timeoutSec) * 1000, INT32_MAX));
    otherOptions.environment = ExternalInstaller::cleanEnvironment(options.os);

    for (const auto& [name, value] : options.extraEnv)
    {
        otherOptions.environment->insert(name, value);
    }

    otherOptions.workingDir = work.path();
    otherOptions.mergeStderr = false;
    otherOptions.captureStderr = true;
    otherOptions.onOutput = [&chunks](std::string_view b)
    {
        chunks.add("out", b);
    };

    otherOptions.onErrorOutput = [&chunks](std::string_view b)
    {
        chunks.add("err", b);
    };

    // polled about every 100 ms while the script runs: the clock for flushing quiet output
    otherOptions.cancelled = [&chunks, &options]
    {
        chunks.tick();
        return options.cancel && options.cancel->load();
    };

    otherOptions.processGroup = true;
    otherOptions.paused = [&options]
    {
        return options.pause && options.pause->load();
    };

    otherOptions.onPauseChanged = options.onPaused;
    const std::string program = line.front();
    line.erase(line.begin());
    const auto otherResult = base::Process::run(program, line, otherOptions);
    chunks.finish();

    result.started = otherResult.started;
    result.timedOut = otherResult.timedOut;
    result.cancelled = otherResult.cancelled;
    result.crashed = otherResult.crashed;
    result.exitCode = otherResult.exitCode;
    result.bytes = chunks.bytes();
    result.truncated = chunks.truncated();

    if (!otherResult.started)
    {
        result.error = otherResult.error;
        return result;
    }

    evaluate(script, chunks.captured(), options, &result);
    return result;
}

void ScriptRunner::evaluate(const fleet::Script& script, const std::string& captured, const Options& options,
                            ScriptResult* r)
{
    for (const ScriptCheck& c : script.checks)
    {
        r->checks.push_back({ c.name, checkHolds(c, captured, *r, options) });
    }
}

// A check that cannot be answered (a program that will not start, a script that never finished) does not hold.
bool ScriptRunner::checkHolds(const ScriptCheck& c, const std::string& captured, const ScriptResult& r,
                              const Options& options)
{
    const bool ended = r.started && !r.timedOut && !r.cancelled && !r.crashed;
    const auto exists = [](const std::string& path)
    {
        return base::Fs::existsAny(path);
    };

    if (const auto known = c.holds(ended, r.exitCode, captured, exists))
    {
        return *known;
    }

    base::Process::Options otherOptions;
    otherOptions.timeoutMs = 60 * 1000;
    otherOptions.discardOutput = true;
    otherOptions.environment = ExternalInstaller::cleanEnvironment(options.os);
    otherOptions.cancelled = [&options]
    {
        return options.cancel && options.cancel->load();
    };

    return base::Process::run(c.value, c.args, otherOptions).ok();
}

} // namespace updraft::agent
