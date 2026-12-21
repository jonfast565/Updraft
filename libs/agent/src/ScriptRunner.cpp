#include "updraft/agent/ScriptRunner.h"

#include "updraft/agent/ExternalInstaller.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent {

using fleet::ScriptCheck;

namespace {

// How each interpreter is asked to run a file, and what that file is called. None reads a profile or rc file.
struct InterpreterRule {
    const char *name;
    const char *file;
    std::vector<std::string> before;   // arguments before the file
    // Windows PowerShell 5.1 reads a file without a byte order mark as ANSI: its scripts are written with one
    bool utf8Bom = false;
};

const std::vector<InterpreterRule> &interpreterRules()
{
    static const std::vector<InterpreterRule> rules = {
        {"sh", "script.sh", {}},
        {"bash", "script.sh", {"--noprofile", "--norc"}},
        {"zsh", "script.zsh", {"-f"}},
        {"powershell", "script.ps1", {"-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File"}, true},
        {"pwsh", "script.ps1", {"-NoProfile", "-NonInteractive", "-File"}, true},
        {"cmd", "script.cmd", {"/d", "/c"}},
        {"python3", "script.py", {"-I"}},
    };
    return rules;
}

const InterpreterRule *ruleFor(const std::string &name)
{
    for (const InterpreterRule &r : interpreterRules()) if (name == r.name) return &r;
    return nullptr;
}

// The length of `s` without an unfinished UTF-8 sequence at its end, so a chunk never splits a character.
std::size_t completeUtf8(std::string_view s)
{
    std::size_t i = s.size(), back = 0;
    while (i > 0 && back < 4 && (static_cast<unsigned char>(s[i - 1]) & 0xC0) == 0x80) { --i; ++back; }
    if (i == 0) return s.size();
    const unsigned char lead = static_cast<unsigned char>(s[i - 1]);
    const std::size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    return need > back + 1 ? i - 1 : s.size();
}

} // namespace

bool ScriptResult::checksPass() const
{
    return std::all_of(checks.begin(), checks.end(), [](const Check &c) { return c.pass; });
}

std::string ScriptResult::outcome() const { return code().empty() ? "applied" : "failed"; }

std::string ScriptResult::code() const
{
    if (!started) return "start";
    if (timedOut) return "timeout";
    if (cancelled) return "cancelled";
    if (crashed) return "crash";
    if (exitCode != 0) return "exit";
    return checksPass() ? std::string() : std::string("check");
}

void OutputChunker::add(std::string_view stream, std::string_view data)
{
    const std::int64_t room = std::max<std::int64_t>(0, std::int64_t(m_o.maxOutput) - m_bytes);
    m_bytes += std::int64_t(data.size());
    const std::string_view kept = data.substr(0, std::size_t(std::min<std::int64_t>(room, std::int64_t(data.size()))));
    if (kept.empty()) return;
    if (m_stream != stream) finish();   // a chunk holds one stream
    m_stream = std::string(stream);
    m_pending.append(kept);
    m_captured.append(kept);
    while (m_pending.size() >= m_o.chunkBytes) flush();
}

void OutputChunker::tick()
{
    if (!m_pending.empty() && Clock::now() - m_started >= std::chrono::milliseconds(m_o.flushMs)) flush();
}

void OutputChunker::finish()
{
    while (!m_pending.empty()) flush();
}

// Hands over up to chunkBytes, holding back a character cut in half unless that is all there is.
void OutputChunker::flush()
{
    m_started = Clock::now();
    if (m_pending.empty()) return;
    std::size_t n = std::min(m_pending.size(), m_o.chunkBytes);
    const std::size_t whole = completeUtf8(std::string_view(m_pending).substr(0, n));
    if (whole > 0) n = whole;
    ScriptChunk c{++m_seq, m_stream, base::Text::sanitizeUtf8(std::string_view(m_pending).substr(0, n))};
    m_pending.erase(0, n);
    if (m_o.onChunk) m_o.onChunk(std::move(c));
}

std::string ScriptRunner::fileName(const std::string &interpreter)
{
    const InterpreterRule *r = ruleFor(interpreter);
    return r ? r->file : "script";
}

// Looked up only in the scrubbed PATH (the system's own folders), never the agent's, so nothing planted earlier on PATH runs.
std::string ScriptRunner::findInterpreter(const std::string &name, const std::string &os)
{
    const bool windows = os == "windows";
    const std::string path = ExternalInstaller::cleanEnvironment(os).value("PATH");
    const std::string exe = windows ? name + ".exe" : name;
    std::vector<std::string> dirs = base::Text::split(path, windows ? ';' : ':');
    if (windows && name == "pwsh") dirs.push_back(base::Environment::system().value("ProgramFiles") + "\\PowerShell\\7");
    if (windows && name == "powershell") dirs.push_back(base::Environment::system().value("SystemRoot") + "\\System32\\WindowsPowerShell\\v1.0");
    if (!windows) for (const char *d : {"/usr/local/bin", "/opt/homebrew/bin"}) dirs.push_back(d);
    for (const std::string &d : dirs) {
        if (d.empty()) continue;
        const std::string candidate = base::Fs::utf8(base::Fs::path(d) / exe);
        if (!base::Process::findExecutable(candidate).empty()) return candidate;
    }
    return {};
}

std::vector<std::string> ScriptRunner::commandLine(const std::string &interpreter, const std::string &file, const std::string &os)
{
    const InterpreterRule *r = ruleFor(interpreter);
    const std::string program = r ? findInterpreter(interpreter, os) : std::string();
    if (program.empty()) return {};
    std::vector<std::string> line{program};
    line.insert(line.end(), r->before.begin(), r->before.end());
    line.push_back(file);
    return line;
}

ScriptResult ScriptRunner::run(const fleet::Script &script, const Options &options)
{
    ScriptResult r;
    const base::ScratchDir work;   // owner-only, removed with everything in it when the run ends
    if (!work.isValid()) { r.error = "cannot make a private folder for the script"; return r; }
    const std::string file = base::Fs::utf8(base::Fs::path(work.path()) / fileName(script.interpreter));
    const InterpreterRule *rule = ruleFor(script.interpreter);
    const std::string body = (rule && rule->utf8Bom ? "\xEF\xBB\xBF" : "") + script.body;
    if (!base::Fs::writeFileAtomic(file, body, base::Fs::Access::Private, &r.error)) return r;
    std::vector<std::string> line = commandLine(script.interpreter, file, options.os);
    if (line.empty()) { r.error = "the " + script.interpreter + " interpreter is not installed"; return r; }
    line.insert(line.end(), script.args.begin(), script.args.end());

    OutputChunker chunks(options);
    base::Process::Options o;
    o.timeoutMs = int(std::min<std::int64_t>(std::int64_t(script.timeoutSec) * 1000, INT32_MAX));
    o.environment = ExternalInstaller::cleanEnvironment(options.os);
    for (const auto &[name, value] : options.extraEnv) o.environment->insert(name, value);
    o.workingDir = work.path();
    o.mergeStderr = false;
    o.captureStderr = true;
    o.onOutput = [&chunks](std::string_view b) { chunks.add("out", b); };
    o.onErrorOutput = [&chunks](std::string_view b) { chunks.add("err", b); };
    // polled about every 100 ms while the script runs: the clock for flushing quiet output
    o.cancelled = [&chunks, &options] { chunks.tick(); return options.cancel && options.cancel->load(); };
    o.processGroup = true;
    o.paused = [&options] { return options.pause && options.pause->load(); };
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
    if (!p.started) { r.error = p.error; return r; }
    evaluate(script, chunks.captured(), options, &r);
    return r;
}

void ScriptRunner::evaluate(const fleet::Script &script, const std::string &captured, const Options &options, ScriptResult *r)
{
    for (const ScriptCheck &c : script.checks) r->checks.push_back({c.name, checkHolds(c, captured, *r, options)});
}

// A check that cannot be answered (a program that will not start, a script that never finished) does not hold.
bool ScriptRunner::checkHolds(const ScriptCheck &c, const std::string &captured, const ScriptResult &r, const Options &options)
{
    std::int64_t want = 0;
    const bool finished = r.started && !r.timedOut && !r.cancelled && !r.crashed;
    switch (c.kind) {
    case ScriptCheck::Kind::ExitCode: return finished && base::Text::toInt64(c.value, &want) && want == r.exitCode;
    case ScriptCheck::Kind::OutputContains: return base::Text::contains(captured, c.value);
    case ScriptCheck::Kind::FileExists: return base::Fs::existsAny(c.value);
    case ScriptCheck::Kind::Program: {
        base::Process::Options o;
        o.timeoutMs = 60 * 1000;
        o.discardOutput = true;
        o.environment = ExternalInstaller::cleanEnvironment(options.os);
        o.cancelled = [&options] { return options.cancel && options.cancel->load(); };
        return base::Process::run(c.value, c.args, o).ok();
    }
    }
    return false;
}

} // namespace updraft::agent
