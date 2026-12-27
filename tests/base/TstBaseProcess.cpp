#include "support/ElapsedTimer.h"
#include "support/Env.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#ifndef _WIN32
#include <unistd.h>
#endif

using updraft::base::Process;

class TstBaseProcess
{
    // tests/support/TestChild.cpp: the same child on every platform
    static std::string child() { return UPDRAFT_TESTCHILD; }

public:
    void runsAndCollectsOutput()
    {
        const auto r = Process::run(child(), { "out:out\\n", "err:err\\n", "exit:3" });
        REQUIRE_MESSAGE(r.started, r.error.c_str());
        UPDRAFT_COMPARE(r.exitCode, 3);
        REQUIRE(!r.ok());
        UPDRAFT_COMPARE(r.output, std::string("out\nerr\n"));
    }

    void findsProgramsInPath()
    {
#ifdef _WIN32
        const auto r = Process::run("cmd", { "/d", "/c", "echo hi" }); // cmd.exe, found on PATH by its bare name
        REQUIRE_MESSAGE(r.ok(), r.error.c_str());
        UPDRAFT_COMPARE(r.output, std::string("hi\r\n"));
        const std::string cmd = Process::findExecutable("cmd");
        REQUIRE_MESSAGE(::updraft::base::Text::lower(cmd).ends_with("/cmd.exe"), cmd);
        UPDRAFT_COMPARE(Process::findExecutable(child().substr(0, child().size() - 4)), child()); // without ".exe"
#else
        const auto r = Process::run("sh", { "-c", "printf hi" });
        REQUIRE_MESSAGE(r.ok(), r.error.c_str());
        UPDRAFT_COMPARE(r.output, std::string("hi"));
        REQUIRE(!Process::findExecutable("sh").empty());
        UPDRAFT_COMPARE(Process::findExecutable("/bin/sh"), std::string("/bin/sh"));
#endif
        REQUIRE(!Process::run("updraft-no-such-tool-here", {}).started);
        REQUIRE(Process::findExecutable("updraft-no-such-tool-here").empty());
        UPDRAFT_COMPARE(Process::findExecutable(child()), child());
        ::updraft::test::TempDir dir;
        const std::string notes = dir.filePath("notes.txt"); // a file, but not a program
        REQUIRE(updraft::base::Fs::writeFileAtomic(notes, "text", updraft::base::Fs::Access::KeepOrShared));
        REQUIRE(Process::findExecutable(notes).empty());
    }

    void reportsThePidOnceStarted()
    {
        std::int64_t pid = 0;
        Process::Options o;
        o.onStarted = [&](std::int64_t p)
        {
            pid = p;
        };

        REQUIRE(Process::run(child(), { "exit:0" }, o).ok());
        REQUIRE(pid > 0);
        pid = 0;
        REQUIRE(!Process::run("updraft-no-such-tool-here", {}, o).started);
        UPDRAFT_COMPARE(pid, std::int64_t(0)); // not called for a child that never ran
    }

    void stderrCanBeCapturedApart()
    {
        Process::Options o;
        o.mergeStderr = false;
        o.captureStderr = true;
        const auto r = Process::run(child(), { "out:out", "err:err", "exit:2" }, o);
        UPDRAFT_COMPARE(r.exitCode, 2);
        UPDRAFT_COMPARE(r.output, std::string("out"));
        UPDRAFT_COMPARE(r.errorOutput, std::string("err"));
        std::string seen;
        o.onErrorOutput = [&](std::string_view piece)
        {
            seen.append(piece);
        };

        const auto streamed = Process::run(child(), { "err:a", "err:b" }, o);
        REQUIRE(streamed.started);
        UPDRAFT_COMPARE(seen, std::string("ab"));
        REQUIRE(streamed.errorOutput.empty()); // a sink takes it instead
    }

    void environmentRemovesAVariable()
    {
        updraft::base::Environment env;
        env.insert("UPDRAFT_A", "1");
        env.insert("UPDRAFT_B", "2");
        env.remove("UPDRAFT_A");
        env.remove("UPDRAFT_NOT_THERE");
        REQUIRE(!env.contains("UPDRAFT_A"));
        UPDRAFT_COMPARE(env.value("UPDRAFT_B"), std::string("2"));
        UPDRAFT_COMPARE(env.entries(), std::vector<std::string>{ "UPDRAFT_B=2" });
    }

    // waiting before reading would deadlock once the pipe buffer is full
    void largeOutputDoesNotDeadlock()
    {
        const auto r = Process::run(child(), { "zeros:1048576" });
        REQUIRE_MESSAGE(r.ok(), r.error.c_str());
        UPDRAFT_COMPARE(r.output.size(), std::size_t(1048576));
    }

    void stdinIsEmpty()
    {
        const auto r = Process::run(child(), { "cat" });
        REQUIRE(r.ok());
        REQUIRE(r.output.empty());
    }

    void timeoutKillsAndSignalsAreCrashes()
    {
        Process::Options o;
        o.timeoutMs = 300;
        ::updraft::test::ElapsedTimer t;
        t.start();
        const auto r = Process::run(child(), { "sleep:30000" }, o);
        REQUIRE(r.timedOut);
        REQUIRE(t.elapsed() < 5000);
        const auto k = Process::run(child(), { "crash" });
        REQUIRE(k.crashed);
        REQUIRE(!k.ok());
    }

    void discardedOutputAndCancel()
    {
        Process::Options quiet;
        quiet.discardOutput = true;
        const auto q = Process::run(child(), { "out:out\\n", "err:err\\n", "exit:3" }, quiet);
        REQUIRE(q.started);
        UPDRAFT_COMPARE(q.exitCode, 3);
        REQUIRE(q.output.empty());

        // cancelled while it runs, with and without an output pipe
        for (const bool discard : { true, false })
        {
            Process::Options o;
            o.discardOutput = discard;
            const auto start = std::chrono::steady_clock::now();
            o.cancelled = [&]
            {
                return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(150);
            };

            const auto r = Process::run(child(), { "sleep:20000" }, o);
            REQUIRE(r.started);
            REQUIRE(r.cancelled);
            REQUIRE(!r.ok());
            REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
        }
    }

    void workingDirStderrCapAndDetached()
    {
        ::updraft::test::TempDir dir;
        const std::string d = ::updraft::test::FileInfo(dir.path()).canonicalFilePath();
        Process::Options o;
        o.workingDir = d;
        o.mergeStderr = false;
        o.discardStderr = true;
        const auto r = Process::run(child(), { "pwd", "err:hidden\\n" }, o);
        REQUIRE(r.ok());
        UPDRAFT_COMPARE(r.output, d + "\n");
        Process::Options cap;
        cap.maxOutput = 1000;
        const auto big = Process::run(child(), { "flood" }, cap);
        REQUIRE(big.outputTooLarge);
        REQUIRE(!big.crashed);
        REQUIRE(!big.ok());
        // a detached child runs on after the call returns, in the folder it was given
        std::string err;
        REQUIRE(Process::startDetached(child(), { "sleep:200", "cwdto:marker" }, d, &err));
        UPDRAFT_TRY(::updraft::test::File::exists(dir.filePath("marker")), 5000);
        UPDRAFT_TRY(updraft::base::Fs::readFile(dir.filePath("marker"), 4096).value_or("") == d, 5000);
        REQUIRE(!Process::startDetached("/no/such/program", {}, "", &err));
        REQUIRE(!err.empty());
#ifndef _WIN32
        // ...in a session of its own (like QProcess::startDetached), so it outlives this process's group: the swap
        // helper must survive the service manager stopping the agent
        REQUIRE(Process::startDetached("/bin/sh", { "-c", "ps -o pgid= -p $$ | tr -d ' ' > group; echo $$ > self" }, d,
                                       &err));
        UPDRAFT_TRY(::updraft::test::File(dir.filePath("self")).size() > 0, 5000);
        UPDRAFT_TRY(::updraft::test::File(dir.filePath("group")).size() > 0, 5000);
        const auto read = [&](const char* n)
        {
            ::updraft::test::File f(dir.filePath(n));
            f.open(::updraft::test::File::ReadOnly);
            return ::updraft::test::TextOps::toInt(::updraft::base::Text::trimmed(f.readAll()));
        };

        UPDRAFT_COMPARE(read("group"), read("self")); // a session leader leads its own group
        REQUIRE(read("group") != std::int64_t(::getpgrp()));
        // ...and with a log of its own: both kinds of output, the variables it was given, a file only the owner reads
        updraft::base::Environment env = updraft::base::Environment::system();
        env.insert("UPDRAFT_TEST_WORD", "hello");
        const std::string log = dir.filePath("log");
        REQUIRE(
            Process::startDetached("/bin/sh", { "-c", "echo $UPDRAFT_TEST_WORD; echo oops >&2" }, d, env, log, &err));
        UPDRAFT_TRY(updraft::base::Fs::readFile(log, 4096).value_or("") == "hello\noops\n", 5000);
        REQUIRE(((std::filesystem::status(log).permissions() &
                  (std::filesystem::perms::group_all | std::filesystem::perms::others_all)) ==
                 std::filesystem::perms::none));
        REQUIRE(!Process::startDetached("/bin/sh", { "-c", "true" }, d, env, dir.filePath("no/such/log"), &err));
#endif
    }

    // A program that leaves a process behind holding its output (vmrun and the VM it starts): with stopAtExit the call
    // returns when the program exits, with what it printed, not when the process left behind closes the pipe. POSIX:
    // a background job of the shell is the process left behind.
    void stopAtExitDoesNotWaitForWhatItLeftBehind()
    {
#ifndef _WIN32
        Process::Options o;
        o.stopAtExit = true;
        o.mergeStderr = false;
        o.captureStderr = true;
        const auto begun = std::chrono::steady_clock::now();
        const auto r = Process::run("/bin/sh", { "-c", "sleep 5 & echo started; echo note >&2" }, o);
        REQUIRE(r.ok());
        UPDRAFT_COMPARE(r.output, std::string("started\n"));
        UPDRAFT_COMPARE(r.errorOutput, std::string("note\n"));
        REQUIRE(std::chrono::steady_clock::now() - begun < std::chrono::seconds(3));
#endif
    }

    // Leaving a long tool: the call returns at once, and the tool finishes by itself though nobody reads what it
    // prints.
    void aChildLeftRunningFinishesByItself()
    {
#ifndef _WIN32
        ::updraft::test::TempDir dir;
        std::atomic<bool> leave{ false };
        Process::Options o;
        o.workingDir = dir.path();
        o.leave = [&]
        {
            return leave.load();
        };

        const auto work = [&]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            leave = true;
        };

        std::thread soon(work);
        const auto begun = std::chrono::steady_clock::now();
        const auto r = Process::run("/bin/sh", { "-c", "sleep 2; echo printed; echo done > finished" }, o);
        soon.join();
        REQUIRE(!r.ok());
        UPDRAFT_COMPARE(r.error, std::string("left running"));
        REQUIRE(std::chrono::steady_clock::now() - begun < std::chrono::milliseconds(1500));
        REQUIRE(!::updraft::test::File::exists(dir.filePath("finished")));
        UPDRAFT_TRY(::updraft::test::File::exists(dir.filePath("finished")), 10000);
#endif
    }

    void environmentAndStreamedOutput()
    {
        updraft::base::Environment env;
        env.insert("ONLY", "this");
        env.insert("EMPTY", "");
        UPDRAFT_COMPARE(env.entries(), std::vector<std::string>({ "EMPTY=", "ONLY=this" }));
        Process::Options o;
        o.environment = env;
        std::string streamed;
        o.onOutput = [&](std::string_view b)
        {
            streamed.append(b);
        };

        const auto r = Process::run(child(), { "env" }, o);
        REQUIRE(r.ok());
        REQUIRE(r.output.empty());
        UPDRAFT_COMPARE(streamed, std::string("EMPTY=\nONLY=this\n"));
        ::updraft::test::Env::set("UPDRAFT_ENV_PROBE", "1");
        UPDRAFT_COMPARE(updraft::base::Environment::system().value("UPDRAFT_ENV_PROBE"), std::string("1"));
        ::updraft::test::Env::unset("UPDRAFT_ENV_PROBE");
        REQUIRE(Process::isAlive(Process::currentPid()));
        REQUIRE(!Process::isAlive(0));
    }

    // A child that prints nothing is still stopped promptly when cancelled.
    void cancelIsSeenWithoutOutput()
    {
        Process::Options o;
        const auto start = std::chrono::steady_clock::now();
        o.cancelled = [&]
        {
            return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(200);
        };

        const auto r = Process::run(child(), { "sleep:30000" }, o);
        REQUIRE(r.cancelled);
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    }

    // A paused child and everything it started print nothing until it is resumed, and the paused time does not count
    // against the time limit: 15 steps of 0.1 s fit in 2.5 s of running time though 2 s of pause make it longer than
    // that.
    void pauseStopsTheWholeGroupAndTheClock()
    {
#ifndef _WIN32
        using namespace std::chrono;
        Process::Options o;
        o.processGroup = true;
        o.timeoutMs = 2500;
        const auto start = steady_clock::now();
        std::atomic<bool> pause{ false };
        std::vector<bool> changes;
        steady_clock::time_point stoppedAt;
        steady_clock::time_point wentAt;
        std::vector<steady_clock::time_point> printed;
        o.onOutput = [&](std::string_view)
        {
            printed.push_back(steady_clock::now());
        };

        o.cancelled = [&]
        {
            const auto t = steady_clock::now() - start;
            pause = t > milliseconds(400) && t < milliseconds(2400);
            return false;
        };

        o.paused = [&]
        {
            return pause.load();
        };

        o.onPauseChanged = [&](bool p)
        {
            changes.push_back(p);
            (p ? stoppedAt : wentAt) = steady_clock::now();
        };

        // the loop runs in a subshell, so only stopping the whole group silences it
        const auto r = Process::run(
            "/bin/sh", { "-c", "(i=0; while [ $i -lt 15 ]; do echo $i; i=$((i+1)); sleep 0.1; done) & wait" }, o);
        REQUIRE_MESSAGE(r.ok(), r.error.c_str());
        UPDRAFT_COMPARE(changes, (std::vector<bool>{ true, false }));
        REQUIRE(steady_clock::now() - start >
                milliseconds(2500)); // longer than the limit in all, but not in running time

        for (const auto& t : printed)
        {
            REQUIRE((t < stoppedAt + milliseconds(150) || t >= wentAt));
        }
#endif
    }

    // Cancelling a child that leads a group ends the processes it started too.
    void cancelEndsTheWholeGroup()
    {
#ifndef _WIN32
        ::updraft::test::TempDir dir;
        const std::string pidFile = dir.path() + "/pid";
        Process::Options o;
        o.processGroup = true;
        const auto start = std::chrono::steady_clock::now();
        o.cancelled = [&]
        {
            return updraft::base::Fs::existsAny(pidFile) &&
                   std::chrono::steady_clock::now() - start > std::chrono::milliseconds(300);
        };

        const auto r = Process::run("/bin/sh", { "-c", "sleep 30 & echo $! > \"$0\"; wait", pidFile }, o);
        REQUIRE(r.cancelled);
        const std::int64_t left = std::stoll(updraft::base::Fs::readFile(pidFile, 64).value_or("0"));
        REQUIRE(left > 0);

        for (int i = 0; i < 100 && Process::isAlive(left); ++i)
        {
            ::usleep(20000);
        }

        REQUIRE(!Process::isAlive(left));
#endif
    }

    // Every platform: a paused child can still be stopped, at once (a stopped process ignores everything but SIGKILL).
    void aPausedChildCanBeStopped()
    {
        Process::Options o;
        o.processGroup = true;
        o.timeoutMs = 60000;
        const auto start = std::chrono::steady_clock::now();
        o.paused = [&]
        {
            return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(100);
        };

        o.cancelled = [&]
        {
            return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(600);
        };

        const auto r = Process::run(child(), { "sleep:30000" }, o);
        REQUIRE(r.cancelled);
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    }

    // Every platform: a paused child finishes once resumed (Windows: NtSuspendProcess on its job's processes).
    void pausedChildFinishesWhenResumed()
    {
        Process::Options o;
        o.processGroup = true;
        o.timeoutMs = 20000;
        const auto start = std::chrono::steady_clock::now();
        std::vector<bool> changes;
        o.paused = [&]
        {
            const auto t = std::chrono::steady_clock::now() - start;
            return t > std::chrono::milliseconds(100) && t < std::chrono::milliseconds(700);
        };

        o.onPauseChanged = [&](bool p)
        {
            changes.push_back(p);
        };

        const auto r = Process::run(child(), { "sleep:900", "out:done\\n" }, o);
        REQUIRE(Process::canPause());
        REQUIRE_MESSAGE(r.ok(), r.error.c_str());
        UPDRAFT_COMPARE(r.output, std::string("done\n"));
        UPDRAFT_COMPARE(changes, (std::vector<bool>{ true, false }));
    }

    void executableDirIsThisTestsFolder()
    {
        REQUIRE(Process::executablePath().starts_with(Process::executableDir() + "/"));
        REQUIRE(Process::executablePath().find("tst_base_process") != std::string::npos);
#ifndef _WIN32 // Windows reads its own UTF-16 command line instead
        char a0[] = "prog";
        char a1[] = "--dir";
        char a2[] = "/opt/My App";
        char* argv[] = { a0, a1, a2, nullptr };
        UPDRAFT_COMPARE(Process::arguments(3, argv), (std::vector<std::string>{ "--dir", "/opt/My App" }));
        REQUIRE(Process::arguments(0, argv).empty());
#endif
        // forwarded output reaches the parent's stdout, so nothing is collected
        Process::Options o;
        o.forwardOutput = true;
        const Process::Outcome r = Process::run(child(), { "out:forwarded\\n", "exit:3" }, o);
        REQUIRE((r.started && r.output.empty()));
        UPDRAFT_COMPARE(r.exitCode, 3);
    }
};

UPDRAFT_CASE(TstBaseProcess, runsAndCollectsOutput)
UPDRAFT_CASE(TstBaseProcess, findsProgramsInPath)
UPDRAFT_CASE(TstBaseProcess, reportsThePidOnceStarted)
UPDRAFT_CASE(TstBaseProcess, environmentRemovesAVariable)
UPDRAFT_CASE(TstBaseProcess, stderrCanBeCapturedApart)
UPDRAFT_CASE(TstBaseProcess, largeOutputDoesNotDeadlock)
UPDRAFT_CASE(TstBaseProcess, stdinIsEmpty)
UPDRAFT_CASE(TstBaseProcess, timeoutKillsAndSignalsAreCrashes)
UPDRAFT_CASE(TstBaseProcess, discardedOutputAndCancel)
UPDRAFT_CASE(TstBaseProcess, workingDirStderrCapAndDetached)
UPDRAFT_CASE(TstBaseProcess, aChildLeftRunningFinishesByItself)
UPDRAFT_CASE(TstBaseProcess, environmentAndStreamedOutput)
UPDRAFT_CASE(TstBaseProcess, stopAtExitDoesNotWaitForWhatItLeftBehind)
UPDRAFT_CASE(TstBaseProcess, cancelIsSeenWithoutOutput)
UPDRAFT_CASE(TstBaseProcess, pauseStopsTheWholeGroupAndTheClock)
UPDRAFT_CASE(TstBaseProcess, cancelEndsTheWholeGroup)
UPDRAFT_CASE(TstBaseProcess, aPausedChildCanBeStopped)
UPDRAFT_CASE(TstBaseProcess, pausedChildFinishesWhenResumed)
UPDRAFT_CASE(TstBaseProcess, executableDirIsThisTestsFolder)
