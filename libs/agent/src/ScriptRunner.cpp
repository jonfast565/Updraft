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
    const fleet::ScriptLanguageDef* d = ScriptLanguages::find(interpreter);
    return d ? d->fileName : "script";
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
    const fleet::ScriptLanguageDef* d = ScriptLanguages::find(interpreter);

    if (!d)
    {
        return "interpreter";
    }

    return ScriptLanguages::locate(interpreter, os).empty() ? d->missingCode : std::string();
}

ScriptResult ScriptRunner::run(const fleet::Script& script, const Options& options)
{
    ScriptResult r;
    const base::ScratchDir work; // owner-only, removed with everything in it when the run ends

    if (!work.isValid())
    {
        r.error = "cannot make a private folder for the script";
        return r;
    }

    const std::string file = base::Fs::utf8(base::Fs::path(work.path()) / fileName(script.interpreter));

    const std::string body = ScriptLanguages::fileBytes(script.interpreter, script.body);
    if (!base::Fs::writeFileAtomic(file, body, base::Fs::Access::Private, &r.error))
    {
        return r;
    }

    std::vector<std::string> line = commandLine(script.interpreter, file, options.os);

    if (line.empty())
    {
        r.error = "the " + script.interpreter + " interpreter is not installed";
        return r;
    }

    line.insert(line.end(), script.args.begin(), script.args.end());

    OutputChunker chunks(options);
    base::Process::Options o;
    o.timeoutMs = int(std::min<std::int64_t>(std::int64_t(script.timeoutSec) * 1000, INT32_MAX));
    o.environment = ExternalInstaller::cleanEnvironment(options.os);

    for (const auto& [name, value] : options.extraEnv)
    {
        o.environment->insert(name, value);
    }

    o.workingDir = work.path();
    o.mergeStderr = false;
    o.captureStderr = true;
    o.onOutput = [&chunks](std::string_view b)
    {
        chunks.add("out", b);
    };

    o.onErrorOutput = [&chunks](std::string_view b)
    {
        chunks.add("err", b);
    };

    // polled about every 100 ms while the script runs: the clock for flushing quiet output
    o.cancelled = [&chunks, &options]
    {
        chunks.tick();
        return options.cancel && options.cancel->load();
    };

    o.processGroup = true;
    o.paused = [&options]
    {
        return options.pause && options.pause->load();
    };

    o.onPauseChanged = options.onPaused;
    const std::string program = line.front();
    line.erase(line.begin());
    const auto p = base::Process::run(program, line, o);
    chunks.finish();

    r.started = p.started;
    r.timedOut = p.timedOut;
    r.cancelled = p.cancelled;
    r.crashed = p.crashed;
    r.exitCode = p.exitCode;
    r.bytes = chunks.bytes();
    r.truncated = chunks.truncated();

    if (!p.started)
    {
        r.error = p.error;
        return r;
    }

    evaluate(script, chunks.captured(), options, &r);
    return r;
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

    base::Process::Options o;
    o.timeoutMs = 60 * 1000;
    o.discardOutput = true;
    o.environment = ExternalInstaller::cleanEnvironment(options.os);
    o.cancelled = [&options]
    {
        return options.cancel && options.cancel->load();
    };

    return base::Process::run(c.value, c.args, o).ok();
}

} // namespace updraft::agent
