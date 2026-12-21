#include "updraft/base/Process.h"

#include <chrono>
#include "Test.h"

#include "Files.h"
#include "TextOps.h"
#include "Utility.h"
#include "updraft/base/Text.h"
#include <cstdint>
#include <string>
#ifndef _WIN32
#include <unistd.h>
#endif

using updraft::base::Process;

class TstBaseProcess {
public:
    void runsAndCollectsOutput()
    {
        const auto r = Process::run("/bin/sh", {"-c", "echo out; echo err >&2; exit 3"});
        REQUIRE(r.started);
        UPDRAFT_COMPARE(r.exitCode, 3);
        REQUIRE(!r.ok());
        UPDRAFT_COMPARE(r.output, std::string("out\nerr\n"));
    }

    void findsProgramsInPath()
    {
        const auto r = Process::run("sh", {"-c", "printf hi"});
        REQUIRE_MESSAGE(r.ok(), r.error.c_str());
        UPDRAFT_COMPARE(r.output, std::string("hi"));
        REQUIRE(!Process::run("updraft-no-such-tool-here", {}).started);
        REQUIRE(!Process::findExecutable("sh").empty());
        REQUIRE(Process::findExecutable("updraft-no-such-tool-here").empty());
        UPDRAFT_COMPARE(Process::findExecutable("/bin/sh"), std::string("/bin/sh"));
        REQUIRE(Process::findExecutable("/etc/hosts").empty());   // a file, but not executable
    }

    void reportsThePidOnceStarted()
    {
        std::int64_t pid = 0;
        Process::Options o;
        o.onStarted = [&](std::int64_t p) { pid = p; };
        REQUIRE(Process::run("sh", {"-c", "exit 0"}, o).ok());
        REQUIRE(pid > 0);
        pid = 0;
        REQUIRE(!Process::run("updraft-no-such-tool-here", {}, o).started);
        UPDRAFT_COMPARE(pid, std::int64_t(0));   // not called for a child that never ran
    }

    void stderrCanBeCapturedApart()
    {
        Process::Options o;
        o.mergeStderr = false;
        o.captureStderr = true;
        const auto r = Process::run("sh", {"-c", "printf out; printf err >&2; exit 2"}, o);
        UPDRAFT_COMPARE(r.exitCode, 2);
        UPDRAFT_COMPARE(r.output, std::string("out"));
        UPDRAFT_COMPARE(r.errorOutput, std::string("err"));
        std::string seen;
        o.onErrorOutput = [&](std::string_view piece) { seen.append(piece); };
        const auto streamed = Process::run("sh", {"-c", "printf a >&2; printf b >&2"}, o);
        REQUIRE(streamed.started);
        UPDRAFT_COMPARE(seen, std::string("ab"));
        REQUIRE(streamed.errorOutput.empty());   // a sink takes it instead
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
        UPDRAFT_COMPARE(env.entries(), std::vector<std::string>{"UPDRAFT_B=2"});
    }

    // waiting before reading would deadlock once the pipe buffer is full
    void largeOutputDoesNotDeadlock()
    {
        const auto r = Process::run("/bin/sh", {"-c", "head -c 1048576 /dev/zero"});
        REQUIRE_MESSAGE(r.ok(), r.error.c_str());
        UPDRAFT_COMPARE(r.output.size(), std::size_t(1048576));
    }

    void stdinIsEmpty()
    {
        const auto r = Process::run("/bin/cat", {});
        REQUIRE(r.ok());
        REQUIRE(r.output.empty());
    }

    void timeoutKillsAndSignalsAreCrashes()
    {
        Process::Options o;
        o.timeoutMs = 300;
        ::updraft::test::ElapsedTimer t;
        t.start();
        const auto r = Process::run("/bin/sleep", {"30"}, o);
        REQUIRE(r.timedOut);
        REQUIRE(t.elapsed() < 5000);
        const auto k = Process::run("/bin/sh", {"-c", "kill -9 $$"});
        REQUIRE(k.crashed);
        REQUIRE(!k.ok());
    }

    void discardedOutputAndCancel()
    {
#ifndef _WIN32
        Process::Options quiet;
        quiet.discardOutput = true;
        const auto q = Process::run("/bin/sh", {"-c", "echo out; echo err >&2; exit 3"}, quiet);
        REQUIRE(q.started);
        UPDRAFT_COMPARE(q.exitCode, 3);
        REQUIRE(q.output.empty());
        // cancelled while it runs, with and without an output pipe
        for (const bool discard : {true, false}) {
            Process::Options o;
            o.discardOutput = discard;
            const auto start = std::chrono::steady_clock::now();
            o.cancelled = [&] { return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(150); };
            const auto r = Process::run("/bin/sleep", {"20"}, o);
            REQUIRE(r.started);
            REQUIRE(r.cancelled);
            REQUIRE(!r.ok());
            REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
        }
#endif
    }

    void workingDirStderrCapAndDetached()
    {
#ifndef _WIN32
        ::updraft::test::TempDir dir;
        const std::string d = ::updraft::test::FileInfo(dir.path()).canonicalFilePath();
        Process::Options o;
        o.workingDir = d;
        o.mergeStderr = false;
        o.discardStderr = true;
        const auto r = Process::run("/bin/sh", {"-c", "pwd -P; echo hidden >&2"}, o);
        REQUIRE(r.ok());
        UPDRAFT_COMPARE(r.output, d + "\n");
        Process::Options cap;
        cap.maxOutput = 1000;
        const auto big = Process::run("/bin/sh", {"-c", "while :; do echo xxxxxxxxxxxxxxxxxxxxxxxx; done"}, cap);
        REQUIRE(big.outputTooLarge);
        REQUIRE(!big.crashed);
        REQUIRE(!big.ok());
        // a detached child runs on after the call returns, in the folder it was given
        std::string err;
        REQUIRE(Process::startDetached("/bin/sh", {"-c", "sleep 0.2; pwd -P > marker"}, d, &err));
        UPDRAFT_TRY(::updraft::test::File::exists(dir.filePath("marker")), 5000);
        REQUIRE(!Process::startDetached("/no/such/program", {}, "", &err));
        REQUIRE(!err.empty());
        // ...in a session of its own (like QProcess::startDetached), so it outlives this process's group: the swap
        // helper must survive the service manager stopping the agent
        REQUIRE(Process::startDetached("/bin/sh", {"-c", "ps -o pgid= -p $$ | tr -d ' ' > group; echo $$ > self"}, d, &err));
        UPDRAFT_TRY(::updraft::test::File(dir.filePath("self")).size() > 0, 5000);
        UPDRAFT_TRY(::updraft::test::File(dir.filePath("group")).size() > 0, 5000);
        const auto read = [&](const char *n) { ::updraft::test::File f(dir.filePath(n)); f.open(::updraft::test::File::ReadOnly); return ::updraft::test::TextOps::toInt(::updraft::base::Text::trimmed(f.readAll())); };
        UPDRAFT_COMPARE(read("group"), read("self"));   // a session leader leads its own group
        REQUIRE(read("group") != std::int64_t(::getpgrp()));
#endif
    }

    // A program that leaves a process behind holding its output (vmrun and the VM it starts): with stopAtExit the call
    // returns when the program exits, with what it printed, not when the process left behind closes the pipe.
    void stopAtExitDoesNotWaitForWhatItLeftBehind()
    {
#ifndef _WIN32
        Process::Options o;
        o.stopAtExit = true;
        o.mergeStderr = false;
        o.captureStderr = true;
        const auto begun = std::chrono::steady_clock::now();
        const auto r = Process::run("/bin/sh", {"-c", "sleep 5 & echo started; echo note >&2"}, o);
        REQUIRE(r.ok());
        UPDRAFT_COMPARE(r.output, std::string("started\n"));
        UPDRAFT_COMPARE(r.errorOutput, std::string("note\n"));
        REQUIRE(std::chrono::steady_clock::now() - begun < std::chrono::seconds(3));
#endif
    }

    void environmentAndStreamedOutput()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("POSIX tools");
#else
        updraft::base::Environment env;
        env.insert("ONLY", "this");
        env.insert("EMPTY", "");
        UPDRAFT_COMPARE(env.entries(), std::vector<std::string>({"EMPTY=", "ONLY=this"}));
        Process::Options o;
        o.environment = env;
        std::string streamed;
        o.onOutput = [&](std::string_view b) { streamed.append(b); };
        const auto r = Process::run("/usr/bin/env", {}, o);
        REQUIRE(r.ok());
        REQUIRE(r.output.empty());
        UPDRAFT_COMPARE(streamed, std::string("EMPTY=\nONLY=this\n"));
        ::updraft::test::Env::set("UPDRAFT_ENV_PROBE", "1");
        UPDRAFT_COMPARE(updraft::base::Environment::system().value("UPDRAFT_ENV_PROBE"), std::string("1"));
        ::updraft::test::Env::unset("UPDRAFT_ENV_PROBE");
        REQUIRE(Process::isAlive(Process::currentPid()));
        REQUIRE(!Process::isAlive(0));
#endif
    }

    // A child that prints nothing is still stopped promptly when cancelled.
    void cancelIsSeenWithoutOutput()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("POSIX tools");
#else
        Process::Options o;
        const auto start = std::chrono::steady_clock::now();
        o.cancelled = [&] { return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(200); };
        const auto r = Process::run("/bin/sleep", {"30"}, o);
        REQUIRE(r.cancelled);
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
#endif
    }

    void executableDirIsThisTestsFolder()
    {
        REQUIRE(Process::executablePath().starts_with(Process::executableDir() + "/"));
        REQUIRE(Process::executablePath().find("tst_base_process") != std::string::npos);
#ifndef _WIN32   // Windows reads its own UTF-16 command line instead
        char a0[] = "prog", a1[] = "--dir", a2[] = "/opt/My App";
        char *argv[] = {a0, a1, a2, nullptr};
        UPDRAFT_COMPARE(Process::arguments(3, argv), (std::vector<std::string>{"--dir", "/opt/My App"}));
        REQUIRE(Process::arguments(0, argv).empty());
#endif
#ifndef _WIN32
        // forwarded output reaches the parent's stdout, so nothing is collected
        Process::Options o;
        o.forwardOutput = true;
        const Process::Outcome r = Process::run("/bin/sh", {"-c", "echo forwarded; exit 3"}, o);
        REQUIRE((r.started && r.output.empty()));
        UPDRAFT_COMPARE(r.exitCode, 3);
#endif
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
UPDRAFT_CASE(TstBaseProcess, environmentAndStreamedOutput)
UPDRAFT_CASE(TstBaseProcess, stopAtExitDoesNotWaitForWhatItLeftBehind)
UPDRAFT_CASE(TstBaseProcess, cancelIsSeenWithoutOutput)
UPDRAFT_CASE(TstBaseProcess, executableDirIsThisTestsFolder)
