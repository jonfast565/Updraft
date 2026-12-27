// run-script on the agent: the script runs without a shell in a scrubbed environment, its whole output is handed over in
// order as it arrives (cut at the cap, never to its tail), checks are facts, and the executor refuses what the owner has not allowed.
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/InstallLogStream.h"
#include "updraft/agent/ScriptRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include "Test.h"
#include "Utility.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using fleet::Script;
using fleet::ScriptCheck;

namespace
{

struct Run
{
    ScriptResult result;
    std::vector<ScriptChunk> chunks;

    std::string all(const std::string& stream) const
    {
        std::string s;

        for (const ScriptChunk& c : chunks)
        {
            if (c.stream == stream)
            {
                s += c.data;
            }
        }

        return s;
    }
};

// The platform the runner is told it is on, and its scripts: sh elsewhere; on Windows the runner's own cmd and
// powershell.
#ifdef _WIN32
constexpr const char* kOs = "windows";
#else
constexpr const char* kOs = "macos";
#endif

Script script(const std::string& interpreter, const std::string& body, std::vector<ScriptCheck> checks = {},
              int timeoutSec = 60)
{
    Script s;
    s.interpreter = interpreter;
    s.body = body;
    s.timeoutSec = timeoutSec;
    s.checks = std::move(checks);
    return s;
}

Script sh(const std::string& body, std::vector<ScriptCheck> checks = {}, int timeoutSec = 60)
{
    return script("sh", body, std::move(checks), timeoutSec);
}

// sh here, PowerShell on Windows
Script native(const std::string& posix, const std::string& powershell, std::vector<ScriptCheck> checks = {},
              int timeoutSec = 60)
{
#ifdef _WIN32
    return script("powershell", powershell, std::move(checks), timeoutSec);
#else
    (void)powershell;
    return sh(posix, std::move(checks), timeoutSec);
#endif
}

// sh here, cmd on Windows (faster to start than PowerShell, for the cases that time things)
Script nativeCmd(const std::string& posix, const std::string& cmd, std::vector<ScriptCheck> checks = {},
                 int timeoutSec = 60)
{
#ifdef _WIN32
    return script("cmd", cmd, std::move(checks), timeoutSec);
#else
    (void)cmd;
    return sh(posix, std::move(checks), timeoutSec);
#endif
}

Run run(const Script& s, std::size_t maxOutput = 1024 * 1024, std::size_t chunkBytes = 16 * 1024, int flushMs = 2000)
{
    Run r;
    ScriptRunner::Options o;
    o.os = kOs;
    o.maxOutput = maxOutput;
    o.chunkBytes = chunkBytes;
    o.flushMs = flushMs;
    o.onChunk = [&r](ScriptChunk c)
    {
        r.chunks.push_back(std::move(c));
    };

    r.result = ScriptRunner::run(s, o);
    return r;
}

class FakeTarget : public CommandTarget
{
public:
    std::string refusal;
    bool started = false;

    void checkNow() override {}

    void setPaused(bool) override {}

    std::string deferralReason() const override { return {}; }

    std::vector<std::string> productNames() const override { return {}; }

    void acceptLicense(const std::string&, const std::string&) override {}

    bool install(const std::string&, const std::string&) override { return false; }

    bool rollback(const std::string&, const std::string&) override { return false; }

    std::string scriptRefusal(const Script&) const override { return refusal; }

    bool startScript(const fleet::Command&) override
    {
        started = true;
        return true;
    }

    JobAnswer job;
    fleet::JobControl asked;

    JobAnswer controlJob(const fleet::Command& c) override
    {
        asked = c.job;
        return job;
    }
};

} // namespace

class TstScriptRunner
{
public:
    void bothStreamsArriveInOrderAndWhole()
    {
        const Run r =
            run(native("echo one\necho two >&2\nprintf 'x%.0s' $(seq 1 40000)\necho\necho three\nexit 0\n",
                       "[Console]::Out.Write(\"one`n\"); [Console]::Error.Write(\"two`n\")\n"
                       "[Console]::Out.Write(('x' * 40000) + \"`n\"); [Console]::Out.Write(\"three`n\")\nexit 0\n",
                       {
                           { "ok", ScriptCheck::Kind::ExitCode, "0", {} },
                           { "said", ScriptCheck::Kind::OutputContains, "three", {} }
                       }));
        REQUIRE(r.result.started);
        UPDRAFT_COMPARE(r.result.exitCode, 0);
        UPDRAFT_COMPARE(r.result.outcome(), std::string("applied"));
        UPDRAFT_COMPARE(r.all("err"), std::string("two\n"));
        const std::string out = r.all("out");
        REQUIRE(out.rfind("one\n", 0) == 0);
        REQUIRE(out.size() == 4 + 40000 + 1 + 6); // the whole output, not its tail
        REQUIRE(base::Text::contains(out, "three\n"));
        UPDRAFT_COMPARE(r.result.bytes, std::int64_t(4 + 4 + 40000 + 1 + 6));
        REQUIRE(!r.result.truncated);

        for (std::size_t i = 0; i < r.chunks.size(); ++i)
        {
            UPDRAFT_COMPARE(r.chunks[i].seq, std::int64_t(i + 1));
            REQUIRE(r.chunks[i].data.size() <= 16 * 1024);
        }

        REQUIRE(r.chunks.size() >= 3); // 40 KB splits into several chunks
        UPDRAFT_COMPARE(r.result.checks.size(), std::size_t(2));
        REQUIRE(r.result.checksPass());
    }

    void quietOutputIsFlushedWhileTheScriptRuns()
    {
        std::vector<std::chrono::steady_clock::time_point> when;
        ScriptRunner::Options o;
        o.os = kOs;
        o.flushMs = 200;
        o.onChunk = [&when](ScriptChunk)
        {
            when.push_back(std::chrono::steady_clock::now());
        };

        const auto start = std::chrono::steady_clock::now();
        const ScriptResult r =
            ScriptRunner::run(nativeCmd("echo first\nsleep 2\necho second\n",
                                        "@echo off\r\necho first\r\nping -n 3 127.0.0.1 >nul\r\necho second\r\n"),
                              o);
        UPDRAFT_COMPARE(r.exitCode, 0);
        REQUIRE(when.size() == 2);
        // the first line went out long before the script ended
        REQUIRE(when[0] - start < std::chrono::milliseconds(1500));
        REQUIRE(when[1] - when[0] > std::chrono::milliseconds(1500));
    }

    void outputPastTheCapIsCountedNotSent()
    {
        const Run r = run(native("printf 'y%.0s' $(seq 1 5000)\n", "[Console]::Out.Write('y' * 5000)\n"), 1000, 256);
        UPDRAFT_COMPARE(r.all("out").size(), std::size_t(1000));
        UPDRAFT_COMPARE(r.result.bytes, std::int64_t(5000));
        REQUIRE(r.result.truncated);
        UPDRAFT_COMPARE(r.result.outcome(), std::string("applied")); // truncation is reported, not a failure
    }

    void aSplitCharacterIsNeverCutInHalf()
    {
        // 3-byte characters across 16-byte chunks
        const Run r = run(
            native(
                "printf '€€€€€€€€€€€€€€€€€€€€'\n",
                "[Console]::OutputEncoding = New-Object System.Text.UTF8Encoding $false\n[Console]::Out.Write('€' * 20)\n"),
            1024 * 1024, 16);

        for (const ScriptChunk& c : r.chunks)
        {
            UPDRAFT_COMPARE(base::Text::sanitizeUtf8(c.data), c.data);
        }

        UPDRAFT_COMPARE(r.all("out"), std::string("€€€€€€€€€€€€€€€€€€€€"));
    }

    void failuresHaveShortCodes()
    {
        const std::string exit3 = "exit 3\n", sleep10 = "sleep 10\n";
        const std::string exit3Cmd = "exit /b 3\r\n", sleep10Cmd = "ping -n 11 127.0.0.1 >nul\r\n";
        UPDRAFT_COMPARE(run(nativeCmd(exit3, exit3Cmd)).result.code(), std::string("exit"));
        UPDRAFT_COMPARE(
            run(nativeCmd(exit3, exit3Cmd, { { "three", ScriptCheck::Kind::ExitCode, "3", {} } })).result.exitCode, 3);
        UPDRAFT_COMPARE(run(nativeCmd(sleep10, sleep10Cmd, {}, 1)).result.code(), std::string("timeout"));
#ifdef _WIN32
        const std::string here = base::Environment::system().value("SystemRoot") + "/System32/cmd.exe";
        const std::vector<std::string> yes = { "/d", "/c", "exit 0" }, no = { "/d", "/c", "exit 1" };
#else
        const std::string here = "/bin/sh";
        const std::vector<std::string> yes = { "-c", "test -d /" }, no = { "-c", "test -d /nonexistent/updraft" };
#endif
        const Run c = run(nativeCmd("true\n", "rem\r\n",
                                    {
                                        { "missing", ScriptCheck::Kind::FileExists, "/nonexistent/updraft", {} },
                                        { "here", ScriptCheck::Kind::FileExists, here, {} },
                                        { "probe", ScriptCheck::Kind::Program, here, yes },
                                        { "nope", ScriptCheck::Kind::Program, here, no }
                                    }));
        UPDRAFT_COMPARE(c.result.code(), std::string("check"));
        UPDRAFT_COMPARE(c.result.checks[0].pass, false);
        UPDRAFT_COMPARE(c.result.checks[1].pass, true);
        UPDRAFT_COMPARE(c.result.checks[2].pass, true);
        UPDRAFT_COMPARE(c.result.checks[3].pass, false);
        // a script that never finished does not meet an exit-code check
        const Run t = run(nativeCmd(sleep10, sleep10Cmd, { { "ok", ScriptCheck::Kind::ExitCode, "-1", {} } }, 1));
        UPDRAFT_COMPARE(t.result.checks[0].pass, false);
    }

    void theEnvironmentIsScrubbedAndTheFolderPrivate()
    {
        ::updraft::test::Env::set("UPDRAFT_SECRET_FOR_TEST", "leak");
        ::updraft::test::Env::set("DYLD_INSERT_LIBRARIES", "/tmp/evil.dylib");
#ifdef _WIN32
        // cd prints the folder; its privacy is ScratchDir's, checked in tst_base_fstime
        const Run r = run(script("cmd", "@echo off\r\nset\r\ncd\r\ndir /b\r\n"));
        ::updraft::test::Env::unset("UPDRAFT_SECRET_FOR_TEST");
        ::updraft::test::Env::unset("DYLD_INSERT_LIBRARIES");
        const std::string out = r.all("out");
        REQUIRE(!base::Text::contains(out, "UPDRAFT_SECRET_FOR_TEST"));
        REQUIRE(!base::Text::contains(out, "DYLD_"));
        REQUIRE_MESSAGE(
            base::Text::contains(out, "PATH=" + base::Environment::system().value("SystemRoot") + "\\System32;"), out);
        REQUIRE(base::Text::contains(out, "script.cmd"));
        std::string dir;

        for (const std::string& l : base::Text::split(out, '\n'))
        {
            if (base::Text::contains(l, "\\updraft-") && !base::Text::contains(l, "="))
            {
                dir = base::Text::trimmed(l);
            }
        }

        REQUIRE_MESSAGE(!dir.empty(), out);
        REQUIRE(!base::Fs::existsAny(dir));
#else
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
#endif
    }

    void argumentsArriveAsWordsWithoutAShell()
    {
        Script s = native("for a in \"$@\"; do echo \"[$a]\"; done\n",
                          "foreach ($a in $args) { [Console]::Out.Write(\"[$a]`n\") }\n");
        s.args = { "two words", "$(touch /tmp/updraft-pwned)", ";rm -rf /" };
        const Run r = run(s);
        UPDRAFT_COMPARE(r.all("out"), std::string("[two words]\n[$(touch /tmp/updraft-pwned)]\n[;rm -rf /]\n"));
        REQUIRE(!base::Fs::existsAny("/tmp/updraft-pwned"));
    }

    void anInterpreterNotInstalledDoesNotStart()
    {
        Script s = sh("x");
#ifndef _WIN32
        s.interpreter = "powershell"; // Windows: sh is the one not installed
#endif
        const Run r = run(s);
        REQUIRE(!r.result.started);
        UPDRAFT_COMPARE(r.result.code(), std::string("start"));
        UPDRAFT_COMPARE(r.result.outcome(), std::string("failed"));
    }

    void cancellingStopsTheScript()
    {
        std::atomic<bool> cancel{ true };
        ScriptRunner::Options o;
        o.os = kOs;
        o.cancel = &cancel;
        const auto start = std::chrono::steady_clock::now();
        const ScriptResult r = ScriptRunner::run(native("sleep 30\n", "Start-Sleep 30\n"), o);
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
        UPDRAFT_COMPARE(r.code(), std::string("cancelled"));
    }

    // A paused script makes no progress and its time limit stands still; resumed, it finishes as if never paused.
    void aPausedScriptHoldsAndItsTimeLimitWaits()
    {
        if (!base::Process::canPause())
        {
            return;
        }

        std::atomic<bool> pause{ false };
        std::vector<bool> changes;
        std::vector<ScriptChunk> chunks;
        ScriptRunner::Options o;
        o.os = kOs;
        o.flushMs = 50;
        o.pause = &pause;
        o.onPaused = [&](bool p)
        {
            changes.push_back(p);
        };

        o.onChunk = [&](ScriptChunk c)
        {
            chunks.push_back(std::move(c));
        };

        std::thread pauser(
            [&]
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(700));
                pause = true;
                std::this_thread::sleep_for(std::chrono::milliseconds(2500));
                pause = false;
            });
        // about 2 s of work under a 3 s limit: with the 2.5 s pause counted it would time out
#ifdef _WIN32
        constexpr std::ptrdiff_t kTicks = 2;
#else
        constexpr std::ptrdiff_t kTicks = 4;
#endif
        const ScriptResult r = ScriptRunner::run(
            nativeCmd("i=0; while [ $i -lt 4 ]; do echo tick; sleep 0.5; i=$((i+1)); done\n",
                      "@echo off\r\nfor /L %%i in (1,1,2) do (echo tick & ping -n 2 127.0.0.1 >nul)\r\n", {}, 3),
            o);
        pauser.join();
        UPDRAFT_COMPARE(r.code(), std::string());
        UPDRAFT_COMPARE(r.outcome(), std::string("applied"));
        UPDRAFT_COMPARE(changes, (std::vector<bool>{ true, false }));
        std::string out;

        for (const ScriptChunk& c : chunks)
        {
            out += c.data;
        }

        UPDRAFT_COMPARE(std::count(out.begin(), out.end(), 't'), kTicks);
    }

    // Stop, pause and resume reach the target with the command they name; a refusal is the command's answer.
    void theExecutorPassesJobControlOn()
    {
        fleet::Command c;
        c.action = fleet::CommandAction::Job;
        c.job = { fleet::JobControl::Op::Pause, "cmd-1" };
        FakeTarget t;
        t.job = { "not-pausable", false };
        auto r = CommandExecutor(t).run(c);
        UPDRAFT_COMPARE(r.outcome, std::string("refused"));
        UPDRAFT_COMPARE(r.code, std::string("not-pausable"));
        UPDRAFT_COMPARE(t.asked.command, std::string("cmd-1"));
        t.job = { "", true };
        r = CommandExecutor(t).run(c);
        UPDRAFT_COMPARE(r.outcome, std::string("applied"));
        UPDRAFT_COMPARE(r.code, std::string("pending"));
        t.job = {};
        UPDRAFT_COMPARE(CommandExecutor(t).run(c).code, std::string());
    }

    void theExecutorRefusesWhatTheOwnerHasNotAllowed()
    {
        fleet::Command c;
        c.action = fleet::CommandAction::RunScript;
        c.script = sh("true\n");
        FakeTarget t;

        for (const char* why : { "scripts-off", "interpreter", "busy" })
        {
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
        InstallLogStream log({ "abcdef0123456789", "cmd-42", "acme", "2.0.0", "update" }, 1024 * 1024,
                             [&](const base::Json& r)
                             {
                                 sent.push_back(r);
                             });
        log.begin();
        UPDRAFT_COMPARE(sent.size(), std::size_t(1));
        UPDRAFT_COMPARE(sent[0]["type"].asString(), std::string("install_log"));
        UPDRAFT_COMPARE(sent[0]["state"].asString(), std::string("running"));
        log.line("Extracting files");
        log.line("[error] could not write /opt/acme/x", true);
        log.line("rolled back");
        log.end("rolledback");
        log.line("after the end is ignored");
        log.end("succeeded"); // only once
        // the lines (stream changes split chunks), all before the end record
        std::string out, err;

        for (std::size_t i = 1; i + 1 < sent.size(); ++i)
        {
            UPDRAFT_COMPARE(sent[i]["type"].asString(), std::string("command_output"));
            UPDRAFT_COMPARE(sent[i]["command"].asString(), std::string("cmd-42"));
            UPDRAFT_COMPARE(sent[i]["seq"].asInt(), std::int64_t(i));
            (sent[i]["stream"].asString() == "err" ? err : out) += sent[i]["data"].asString();
        }

        UPDRAFT_COMPARE(out, std::string("Extracting files\nrolled back\n"));
        UPDRAFT_COMPARE(err, std::string("[error] could not write /opt/acme/x\n"));
        const base::Json& last = sent.back();
        UPDRAFT_COMPARE(last["type"].asString(), std::string("install_log"));
        UPDRAFT_COMPARE(last["state"].asString(), std::string("rolledback"));
        UPDRAFT_COMPARE(last["bytes"].asInt(), std::int64_t(17 + 36 + 12));
        REQUIRE(InstallLogStream::newLogId().rfind("job-", 0) == 0);
        // paused and going again are records of their own, not the end
        sent.clear();
        InstallLogStream paused({ "abcdef0123456789", "cmd-43", "acme", "2.0.0", "update" }, 1024,
                                [&](const base::Json& r)
                                {
                                    sent.push_back(r);
                                });
        paused.begin();
        paused.setPaused(true);
        paused.setPaused(false);
        paused.line("going on");
        paused.end("succeeded");
        UPDRAFT_COMPARE(sent[1]["state"].asString(), std::string("paused"));
        REQUIRE(!sent[1].contains("bytes"));
        UPDRAFT_COMPARE(sent[2]["state"].asString(), std::string("running"));
        UPDRAFT_COMPARE(sent[3]["type"].asString(), std::string("command_output"));
        UPDRAFT_COMPARE(sent.back()["state"].asString(), std::string("succeeded"));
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
UPDRAFT_CASE(TstScriptRunner, aPausedScriptHoldsAndItsTimeLimitWaits)
UPDRAFT_CASE(TstScriptRunner, theExecutorPassesJobControlOn)
UPDRAFT_CASE(TstScriptRunner, theExecutorRefusesWhatTheOwnerHasNotAllowed)
UPDRAFT_CASE(TstScriptRunner, anInstallLogStreamsBetweenItsStartAndEndRecords)
