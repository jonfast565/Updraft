// run-script on the agent: the script runs without a shell in a scrubbed environment, its whole output is handed over in
// order as it arrives (cut at the cap, never to its tail), checks are facts, and the executor refuses what the owner has not allowed.
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/InstallLogStream.h"
#include "updraft/agent/ScriptRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include "Test.h"
#include "Utility.h"

#include <chrono>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using fleet::Script;
using fleet::ScriptCheck;

namespace {

struct Run {
    ScriptResult result;
    std::vector<ScriptChunk> chunks;
    std::string all(const std::string &stream) const
    {
        std::string s;
        for (const ScriptChunk &c : chunks) if (c.stream == stream) s += c.data;
        return s;
    }
};

Script sh(const std::string &body, std::vector<ScriptCheck> checks = {}, int timeoutSec = 60)
{
    Script s;
    s.interpreter = "sh";
    s.body = body;
    s.timeoutSec = timeoutSec;
    s.checks = std::move(checks);
    return s;
}

Run run(const Script &s, std::size_t maxOutput = 1024 * 1024, std::size_t chunkBytes = 16 * 1024, int flushMs = 2000)
{
    Run r;
    ScriptRunner::Options o;
    o.os = "macos";
    o.maxOutput = maxOutput;
    o.chunkBytes = chunkBytes;
    o.flushMs = flushMs;
    o.onChunk = [&r](ScriptChunk c) { r.chunks.push_back(std::move(c)); };
    r.result = ScriptRunner::run(s, o);
    return r;
}

class FakeTarget : public CommandTarget {
public:
    std::string refusal;
    bool started = false;
    void checkNow() override {}
    void setPaused(bool) override {}
    std::string deferralReason() const override { return {}; }
    std::vector<std::string> productNames() const override { return {}; }
    void acceptLicense(const std::string &, const std::string &) override {}
    bool install(const std::string &, const std::string &) override { return false; }
    bool rollback(const std::string &, const std::string &) override { return false; }
    std::string scriptRefusal(const Script &) const override { return refusal; }
    bool startScript(const fleet::Command &) override { started = true; return true; }
};

} // namespace

class TstScriptRunner {
public:
    void bothStreamsArriveInOrderAndWhole()
    {
        const Run r = run(sh("echo one\necho two >&2\nprintf 'x%.0s' $(seq 1 40000)\necho\necho three\nexit 0\n",
                             {{"ok", ScriptCheck::Kind::ExitCode, "0", {}}, {"said", ScriptCheck::Kind::OutputContains, "three", {}}}));
        REQUIRE(r.result.started);
        UPDRAFT_COMPARE(r.result.exitCode, 0);
        UPDRAFT_COMPARE(r.result.outcome(), std::string("applied"));
        UPDRAFT_COMPARE(r.all("err"), std::string("two\n"));
        const std::string out = r.all("out");
        REQUIRE(out.rfind("one\n", 0) == 0);
        REQUIRE(out.size() == 4 + 40000 + 1 + 6);   // the whole output, not its tail
        REQUIRE(base::Text::contains(out, "three\n"));
        UPDRAFT_COMPARE(r.result.bytes, std::int64_t(4 + 4 + 40000 + 1 + 6));
        REQUIRE(!r.result.truncated);
        for (std::size_t i = 0; i < r.chunks.size(); ++i) {
            UPDRAFT_COMPARE(r.chunks[i].seq, std::int64_t(i + 1));
            REQUIRE(r.chunks[i].data.size() <= 16 * 1024);
        }
        REQUIRE(r.chunks.size() >= 3);   // 40 KB splits into several chunks
        UPDRAFT_COMPARE(r.result.checks.size(), std::size_t(2));
        REQUIRE(r.result.checksPass());
    }

    void quietOutputIsFlushedWhileTheScriptRuns()
    {
        std::vector<std::chrono::steady_clock::time_point> when;
        ScriptRunner::Options o;
        o.os = "macos";
        o.flushMs = 200;
        o.onChunk = [&when](ScriptChunk) { when.push_back(std::chrono::steady_clock::now()); };
        const auto start = std::chrono::steady_clock::now();
        const ScriptResult r = ScriptRunner::run(sh("echo first\nsleep 2\necho second\n"), o);
        UPDRAFT_COMPARE(r.exitCode, 0);
        REQUIRE(when.size() == 2);
        // the first line went out long before the script ended
        REQUIRE(when[0] - start < std::chrono::milliseconds(1500));
        REQUIRE(when[1] - when[0] > std::chrono::milliseconds(1500));
    }

    void outputPastTheCapIsCountedNotSent()
    {
        const Run r = run(sh("printf 'y%.0s' $(seq 1 5000)\n"), 1000, 256);
        UPDRAFT_COMPARE(r.all("out").size(), std::size_t(1000));
        UPDRAFT_COMPARE(r.result.bytes, std::int64_t(5000));
        REQUIRE(r.result.truncated);
        UPDRAFT_COMPARE(r.result.outcome(), std::string("applied"));   // truncation is reported, not a failure
    }

    void aSplitCharacterIsNeverCutInHalf()
    {
        // 3-byte characters across 16-byte chunks
        const Run r = run(sh("printf '€€€€€€€€€€€€€€€€€€€€'\n"), 1024 * 1024, 16);
        for (const ScriptChunk &c : r.chunks) UPDRAFT_COMPARE(base::Text::sanitizeUtf8(c.data), c.data);
        UPDRAFT_COMPARE(r.all("out"), std::string("€€€€€€€€€€€€€€€€€€€€"));
    }

    void failuresHaveShortCodes()
    {
        UPDRAFT_COMPARE(run(sh("exit 3\n")).result.code(), std::string("exit"));
        UPDRAFT_COMPARE(run(sh("exit 3\n", {{"three", ScriptCheck::Kind::ExitCode, "3", {}}})).result.exitCode, 3);
        UPDRAFT_COMPARE(run(sh("sleep 10\n", {}, 1)).result.code(), std::string("timeout"));
        const Run c = run(sh("true\n", {{"missing", ScriptCheck::Kind::FileExists, "/nonexistent/updraft", {}},
                                        {"here", ScriptCheck::Kind::FileExists, "/bin/sh", {}},
                                        {"probe", ScriptCheck::Kind::Program, "/bin/test", {"-d", "/"}},
                                        {"nope", ScriptCheck::Kind::Program, "/bin/test", {"-d", "/nonexistent/updraft"}}}));
        UPDRAFT_COMPARE(c.result.code(), std::string("check"));
        UPDRAFT_COMPARE(c.result.checks[0].pass, false);
        UPDRAFT_COMPARE(c.result.checks[1].pass, true);
        UPDRAFT_COMPARE(c.result.checks[2].pass, true);
        UPDRAFT_COMPARE(c.result.checks[3].pass, false);
        // a script that never finished does not meet an exit-code check
        const Run t = run(sh("sleep 10\n", {{"ok", ScriptCheck::Kind::ExitCode, "-1", {}}}, 1));
        UPDRAFT_COMPARE(t.result.checks[0].pass, false);
    }

    void theEnvironmentIsScrubbedAndTheFolderPrivate()
    {
        ::updraft::test::Env::set("UPDRAFT_SECRET_FOR_TEST", "leak");
        ::updraft::test::Env::set("DYLD_INSERT_LIBRARIES", "/tmp/evil.dylib");
        const Run r = run(sh("env\npwd\nls -ld .\nls\n"));
        ::updraft::test::Env::unset("UPDRAFT_SECRET_FOR_TEST");
        ::updraft::test::Env::unset("DYLD_INSERT_LIBRARIES");
        const std::string out = r.all("out");
        REQUIRE(!base::Text::contains(out, "UPDRAFT_SECRET_FOR_TEST"));
        REQUIRE(!base::Text::contains(out, "DYLD_"));
        REQUIRE(base::Text::contains(out, "PATH=/usr/bin:/bin:/usr/sbin:/sbin"));
        REQUIRE(base::Text::contains(out, "drwx------"));
        REQUIRE(base::Text::contains(out, "script.sh"));
        // the folder is gone afterwards
        const std::string dir = base::Text::split(out.substr(out.find("\n/") + 1), '\n')[0];
        REQUIRE(!dir.empty());
        REQUIRE(!base::Fs::existsAny(dir));
    }

    void argumentsArriveAsWordsWithoutAShell()
    {
        Script s = sh("for a in \"$@\"; do echo \"[$a]\"; done\n");
        s.args = {"two words", "$(touch /tmp/updraft-pwned)", ";rm -rf /"};
        const Run r = run(s);
        UPDRAFT_COMPARE(r.all("out"), std::string("[two words]\n[$(touch /tmp/updraft-pwned)]\n[;rm -rf /]\n"));
        REQUIRE(!base::Fs::existsAny("/tmp/updraft-pwned"));
    }

    void anInterpreterNotInstalledDoesNotStart()
    {
        Script s = sh("x");
        s.interpreter = "powershell";
        const Run r = run(s);
        REQUIRE(!r.result.started);
        UPDRAFT_COMPARE(r.result.code(), std::string("start"));
        UPDRAFT_COMPARE(r.result.outcome(), std::string("failed"));
    }

    void cancellingStopsTheScript()
    {
        std::atomic<bool> cancel{true};
        ScriptRunner::Options o;
        o.os = "macos";
        o.cancel = &cancel;
        const auto start = std::chrono::steady_clock::now();
        const ScriptResult r = ScriptRunner::run(sh("sleep 30\n"), o);
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
        UPDRAFT_COMPARE(r.code(), std::string("cancelled"));
    }

    void theExecutorRefusesWhatTheOwnerHasNotAllowed()
    {
        fleet::Command c;
        c.action = fleet::CommandAction::RunScript;
        c.script = sh("true\n");
        FakeTarget t;
        for (const char *why : {"scripts-off", "interpreter", "busy"}) {
            t.refusal = why;
            const auto r = CommandExecutor(t).run(c);
            UPDRAFT_COMPARE(r.outcome, std::string("refused"));
            UPDRAFT_COMPARE(r.code, std::string(why));
            REQUIRE(!t.started);
        }
        t.refusal.clear();
        const auto r = CommandExecutor(t).run(c);
        UPDRAFT_COMPARE(r.outcome, std::string("applied"));
        UPDRAFT_COMPARE(r.code, std::string("started"));
        REQUIRE(t.started);
    }

    void anInstallLogStreamsBetweenItsStartAndEndRecords()
    {
        std::vector<base::Json> sent;
        InstallLogStream log({"abcdef0123456789", "cmd-42", "acme", "2.0.0", "update"}, 1024 * 1024, [&](const base::Json &r) { sent.push_back(r); });
        log.begin();
        UPDRAFT_COMPARE(sent.size(), std::size_t(1));
        UPDRAFT_COMPARE(sent[0]["type"].asString(), std::string("install_log"));
        UPDRAFT_COMPARE(sent[0]["state"].asString(), std::string("running"));
        log.line("Extracting files");
        log.line("[error] could not write /opt/acme/x", true);
        log.line("rolled back");
        log.end("rolledback");
        log.line("after the end is ignored");
        log.end("succeeded");   // only once
        // the lines (stream changes split chunks), all before the end record
        std::string out, err;
        for (std::size_t i = 1; i + 1 < sent.size(); ++i) {
            UPDRAFT_COMPARE(sent[i]["type"].asString(), std::string("command_output"));
            UPDRAFT_COMPARE(sent[i]["command"].asString(), std::string("cmd-42"));
            UPDRAFT_COMPARE(sent[i]["seq"].asInt(), std::int64_t(i));
            (sent[i]["stream"].asString() == "err" ? err : out) += sent[i]["data"].asString();
        }
        UPDRAFT_COMPARE(out, std::string("Extracting files\nrolled back\n"));
        UPDRAFT_COMPARE(err, std::string("[error] could not write /opt/acme/x\n"));
        const base::Json &last = sent.back();
        UPDRAFT_COMPARE(last["type"].asString(), std::string("install_log"));
        UPDRAFT_COMPARE(last["state"].asString(), std::string("rolledback"));
        UPDRAFT_COMPARE(last["bytes"].asInt(), std::int64_t(17 + 36 + 12));
        REQUIRE(InstallLogStream::newLogId().rfind("job-", 0) == 0);
        UPDRAFT_COMPARE(InstallLogStream::newLogId().size(), std::size_t(20));
    }
};

UPDRAFT_CASE(TstScriptRunner, bothStreamsArriveInOrderAndWhole)
UPDRAFT_CASE(TstScriptRunner, quietOutputIsFlushedWhileTheScriptRuns)
UPDRAFT_CASE(TstScriptRunner, outputPastTheCapIsCountedNotSent)
UPDRAFT_CASE(TstScriptRunner, aSplitCharacterIsNeverCutInHalf)
UPDRAFT_CASE(TstScriptRunner, failuresHaveShortCodes)
UPDRAFT_CASE(TstScriptRunner, theEnvironmentIsScrubbedAndTheFolderPrivate)
UPDRAFT_CASE(TstScriptRunner, argumentsArriveAsWordsWithoutAShell)
UPDRAFT_CASE(TstScriptRunner, anInterpreterNotInstalledDoesNotStart)
UPDRAFT_CASE(TstScriptRunner, cancellingStopsTheScript)
UPDRAFT_CASE(TstScriptRunner, theExecutorRefusesWhatTheOwnerHasNotAllowed)
UPDRAFT_CASE(TstScriptRunner, anInstallLogStreamsBetweenItsStartAndEndRecords)
