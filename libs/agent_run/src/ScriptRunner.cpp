#include "updraft/agent_run/ScriptRunner.h"

#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/agent_run/OutputChunker.h"
#include "updraft/agent_run/ScriptResult.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/script_text/ScriptLanguageDef.h"
#include "updraft/script_text/ScriptLanguages.h"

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

base::Process::Options ScriptRunner::processOptions(const Options& options, int timeoutSec, const std::string& folder,
                                                    OutputChunker& chunks)
{
    base::Process::Options process;
    process.timeoutMs = int(std::min<std::int64_t>(std::int64_t(timeoutSec) * 1000, INT32_MAX));
    process.environment = ExternalInstaller::cleanEnvironment(options.os);

    for (const auto& [name, value] : options.extraEnv)
    {
        process.environment->insert(name, value);
    }

    process.workingDir = folder;
    process.mergeStderr = false;
    process.captureStderr = true;

    process.onOutput = [&chunks](std::string_view bytes)
    {
        chunks.add("out", bytes);
    };

    process.onErrorOutput = [&chunks](std::string_view bytes)
    {
        chunks.add("err", bytes);
    };

    // polled about every 100 ms while the script runs: the clock for flushing quiet output
    process.cancelled = [&chunks, &options]
    {
        chunks.tick();
        return options.cancel && options.cancel->load();
    };

    process.processGroup = true;

    process.paused = [&options]
    {
        return options.pause && options.pause->load();
    };

    process.onPauseChanged = options.onPaused;
    return process;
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
    const auto process = processOptions(options, script.timeoutSec, work.path(), chunks);
    const std::string program = line.front();

    line.erase(line.begin());

    const auto outcome = base::Process::run(program, line, process);

    chunks.finish();

    result.started = outcome.started;
    result.timedOut = outcome.timedOut;
    result.cancelled = outcome.cancelled;
    result.crashed = outcome.crashed;
    result.exitCode = outcome.exitCode;
    result.bytes = chunks.bytes();
    result.truncated = chunks.truncated();

    if (!outcome.started)
    {
        result.error = outcome.error;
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
