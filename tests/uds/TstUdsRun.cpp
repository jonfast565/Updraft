#include "support/Dir.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/JsonOps.h"
#include "support/ListOps.h"
#include "support/MapOps.h"
#include "support/Process.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "UdsRunRecordingHost.h"
#include "updraft/base/Text.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/StateJournalSink.h"
#include "updraft/uds/Target.h"
#include "updraft/uds/TraceEvent.h"

#include <cstdint>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace updraft;
using namespace updraft::uds;

namespace
{

std::string hostTarget()
{
#if defined(__APPLE__)
    return std::string("macos-arm64");
#elif defined(__linux__)
    return std::string("linux-x64");
#elif defined(__HAIKU__)
    return std::string("haiku-x64");
#else
    return std::string("windows-x64");
#endif
}

using updraft::test::snapshot;

}

class TstUdsRun
{
    ::updraft::test::TempDir m_dir;
    std::string root;
    std::string payload;

    Program compile(const std::string& src, std::vector<std::string>* msgs = nullptr)
    {
        CompileOptions options;
        options.target = *Target::parse(hostTarget());
        options.payloadDir = payload;
        const auto compiled = compileSource("t.uds", src, options);

        if (msgs)
        {
            for (const auto& d : compiled.diagnostics)
            {
                ::updraft::test::ListOps::append(*msgs, { d.toString() });
            }
        }

        if (!compiled.ok())
        {
            std::vector<std::string> list;

            for (const auto& d : compiled.diagnostics)
            {
                ::updraft::test::ListOps::append(list, { d.toString() });
            }

            FAIL(("script did not compile:\n" + ::updraft::base::Text::join(list, std::string(1, '\n'))).c_str());
            return Program{};
        }

        return *compiled.program;
    }

    // Sandboxed options; INSTDIR lives in the sandbox as well.
    RunOptions options(const std::string& sandbox)
    {
        RunOptions runOptions;
        runOptions.system = SystemContext::sandbox(sandbox);
        runOptions.payloadDir = payload;
        runOptions.instDir = sandbox + "/app";
        runOptions.backupDir = sandbox + "/backup";

        return runOptions;
    }

    static const char* kScript;

    // What is not as it was before.
    static std::vector<std::string> differences(const std::map<std::string, std::string>& before,
                                                const std::map<std::string, std::string>& after)
    {
        std::vector<std::string> diff;

        for (const auto& [path, state] : before)
        {
            if (::updraft::test::MapOps::value(after, path) != state)
            {
                ::updraft::test::ListOps::append(diff, { "changed/missing: " + path });
            }
        }

        for (const auto& [path, state] : after)
        {
            if (!before.contains(path))
            {
                ::updraft::test::ListOps::append(diff, { "extra: " + path });
            }
        }

        return diff;
    }

    // Where a run was made to crash, for the messages.
    struct CrashPoint
    {
        std::string mode;
        std::string point;
    };

    // Runs the program until it "dies" and returns its job in the database.
    int crash(const Program& program, const std::string& sb, const FaultInjection& fault, const CrashPoint& at)
    {
        StateDb db;

        REQUIRE(db.open(sb + "-state.db"));

        const int job = db.createJob("t", "install", "", "1.0.0");

        REQUIRE(job > 0);

        StateJournalSink sink(&db, job);
        RunOptions runOptions = options(sb);
        runOptions.journalSink = &sink;
        runOptions.backupDir = Journal::backupDirFor(sb + "-state", job);
        runOptions.autoRollback = false;
        runOptions.fault = fault;

        const RunResult result = Interpreter::run(program, runOptions);

        REQUIRE_MESSAGE(result.crashed,
                        ("mode " + at.mode + " point " + at.point + " did not crash: " + result.error).c_str());
        db.close(); // the process "dies": nothing but files remain
        return job;
    }

    void crashAndRecover(const Program& program, const std::string& sb, const FaultInjection& fault,
                         const CrashPoint& at)
    {
        const auto before = snapshot(sb);
        const int job = crash(program, sb, fault, at);
        const std::string dbPath = sb + "-state.db";
        const std::string stateDir = sb + "-state";

        StateDb db; // restart

        REQUIRE(db.open(dbPath));

        const RollbackReport report = recoverJob(&db, job, Journal::backupDirFor(stateDir, job));

        REQUIRE_MESSAGE(report.ok, (::updraft::base::Text::join(report.warnings, "; ")).c_str());
        REQUIRE(recoverJob(&db, job, Journal::backupDirFor(stateDir, job)).ok); // idempotent

        const auto after = snapshot(sb);
        if (before != after)
        {
            FAIL(("not restored after crash (mode " + at.mode + ", point " + at.point + "):\n" +
                  ::updraft::base::Text::join(differences(before, after), std::string(1, '\n')))
                     .c_str());
        }

        db.close();
        ::updraft::test::Dir(sb).removeRecursively();
        ::updraft::test::Dir(stateDir).removeRecursively();
        ::updraft::test::File::remove(dbPath);
    }

public:
    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = ::updraft::test::FileInfo(m_dir.path()).canonicalFilePath();
        payload = root + "/payload";
        REQUIRE(updraft::test::writeFile(payload + "/bin/app", "#!/bin/sh\necho hi\n",
                                         ::updraft::test::File::ReadOwner | ::updraft::test::File::WriteOwner |
                                             ::updraft::test::File::ExeOwner));
        REQUIRE(updraft::test::writeFile(payload + "/bin/lib/data.bin", std::string(5000, 'd')));
        REQUIRE(updraft::test::writeFile(payload + "/config.ini", "[core]\nname=x\n"));
        REQUIRE(updraft::test::writeFile(payload + "/README.txt", "readme\n"));
        ::updraft::test::Dir().mkpath(payload + "/empty/sub");
        REQUIRE(Interpreter::missingImplementations().empty());
    }

    void requirementsAreCheckedBeforeAnything()
    {
        REQUIRE(updraft::test::writeFile(payload + "/prereq/vc_redist.exe", "MZ fake"));

        auto script = [](const std::string& reqs)
        {
            return ::updraft::base::Text::qtArg(
                std::string(
                    "Name \"R\"\nVersion 1.0.0\nInstallDir \"$TEMP/r\"\n%1\nSection \"s\"\n  CreateDirectory \"$INSTDIR/d\"\nSectionEnd\n"
                    "Function Ok\n  Return\nFunctionEnd\n"
                    "Function No\n  Abort \"Close the other app first.\"\nFunctionEnd\n"),
                reqs);
        };

        const std::string os = ::updraft::test::TextOps::section(hostTarget(), '-', 0, 0);

        auto run = [&](const std::string& name, const std::string& reqs, const std::string& machine,
                       UdsRunRecordingHost* h = nullptr)
        {
            const std::string sb = root + "/req-" + name;

            if (!machine.empty())
            {
                updraft::test::writeFile(sb + "/sys/prereqs.json", machine);
            }

            RunOptions runOptions = options(sb);
            UdsRunRecordingHost local;
            runOptions.host = h ? h : &local;

            return Interpreter::run(compile(script(reqs)), runOptions);
        };

        // met: os, disk, runtime (registry-free names come from prereqs.json in a sandbox), command, check
        RunResult result = run(
            "met",
            ::updraft::base::Text::replaceAll(
                ::updraft::base::Text::qtArg(
                    std::string(
                        "Requires os \"%1>=10\" \"amiga\"\nRequires diskspace 1MB\nRequires memory 4GB\nRequires runtime dotnet \"8.0\"\n"
                        "Requires command \"python3>=3.10\"\nRequires check Ok"),
                    os == "macos" ? "macos" : os),
                "\"amiga\"", "\"linux\""),
            R"({"os":{"version":"14.2"},"free_bytes":5000000,"memory_bytes":4100000000,"commands":{"python3 --version":"Python 3.11.2","dotnet --list-runtimes":"Microsoft.NETCore.App 8.0.4 [/x]\nMicrosoft.NETCore.App 9.0.1 [/x]"}})");

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        REQUIRE(::updraft::test::FileInfo(root + "/req-met/app/d").isDir());

        // unmet: every message at once, and nothing ran
        result = run(
            "unmet",
            ::updraft::base::Text::qtArg(
                std::string(
                    "Requires os \"%1>=99\"\nRequires diskspace 10GB\nRequires memory 8GB\nRequires runtime dotnet \"10.0\"\nRequires command \"python3>=3.12\"\nRequires check No"),
                os),
            R"({"os":{"version":"14.2"},"free_bytes":5000000,"memory_bytes":4100000000,"commands":{"python3 --version":"Python 3.11.2","dotnet --list-runtimes":"Microsoft.NETCore.App 9.0.1 [/x]"}})");
        REQUIRE(!result.ok);

        for (const char* needle :
             {
                 "99 or later", "Not enough disk space", "needs 8.0 GB of memory; this computer has 4.1 GB",
                 "dotnet 10.0 is required but not installed", "python3 3.12 or later is required; 3.11.2 was found",
                 "Close the other app first."
             })
        {
            REQUIRE_MESSAGE(::updraft::base::Text::contains(result.error, std::string_view(needle)),
                            (result.error).c_str());
        }

        REQUIRE(!::updraft::test::FileInfo::exists(root + "/req-unmet/app/d"));
        UPDRAFT_COMPARE(result.journalRows, 0);

        // a desktop: a Mac has one, elsewhere the system says so
        result = run("bare", "Requires desktop", {});
        UPDRAFT_COMPARE(result.ok, os == "macos");
        REQUIRE((result.ok || ::updraft::base::Text::contains(result.error, "needs a computer with a desktop")));
        REQUIRE(updraft::test::writeFile(
            root + "/req-shown/sys/registry.json",
            R"({"hklm\\software\\microsoft\\windows nt\\currentversion":{"installationtype":{"t":"sz","v":"Client"}}})"));
        REQUIRE(::updraft::base::Fs::makeDirs(root + "/req-shown/sys/usr/share/xsessions"));
        result = run("shown", "Requires desktop", {});
        REQUIRE_MESSAGE(result.ok, result.error);

        // one part's own: it matters only where that part is chosen
        const std::string parts = "Name \"R\"\nVersion 1.0.0\nInstallDir \"$TEMP/r\"\nRequires os \"" + os +
                                  ">=99\" /section EXTRA\nSection \"s\"\n  CreateDirectory \"$INSTDIR/d\"\nSectionEnd\n"
                                  "Section /o \"e\" EXTRA\n  CreateDirectory \"$INSTDIR/e\"\nSectionEnd\n";
        for (const bool chosen : { false, true })
        {
            const std::string sb = root + (chosen ? "/req-with" : "/req-without");

            updraft::test::writeFile(sb + "/sys/prereqs.json", R"({"os":{"version":"14.2"}})");

            RunOptions partly = options(sb);
            partly.selectionGiven = true;
            partly.selectedSections = { "s" };

            if (chosen)
            {
                partly.selectedSections.push_back("EXTRA");
            }

            result = Interpreter::run(compile(parts), partly);
            UPDRAFT_COMPARE(result.ok, !chosen);
            UPDRAFT_COMPARE(::updraft::test::FileInfo(sb + "/app/d").isDir(), !chosen);
        }

        // a bundled installer runs only when needed; it is journaled as irreversible
        const std::string vc =
            "Requires runtime vcredist-x64 \"14.38\" /installer \"prereq/vc_redist.exe\" /args \"/install /quiet /norestart\"";
        UdsRunRecordingHost h1;

        result = run("inst", vc, "{}", &h1);
        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        REQUIRE(::updraft::base::Text::contains(::updraft::base::Text::join(h1.lines, std::string(1, '\n')),
                                                "would run prereq/vc_redist.exe /install /quiet /norestart"));

        UdsRunRecordingHost h2;

        result = run("inst", vc, {}, &h2); // same machine again: already there
        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        REQUIRE(
            !::updraft::base::Text::contains(::updraft::base::Text::join(h2.lines, std::string(1, '\n')), "would run"));
        REQUIRE(::updraft::base::Text::contains(::updraft::base::Text::join(h2.lines, std::string(1, '\n')),
                                                "Requirement: vcredist-x64 14.38 (14.38)"));

        // the fake Windows registry is where vcredist is found (as on a real Windows)
        REQUIRE(updraft::test::writeFile(
            root + "/req-reg/sys/registry.json",
            R"({"hklm\\software\\microsoft\\visualstudio\\14.0\\vc\\runtimes\\x64":{"installed":{"t":"dword","v":"1"},"version":{"t":"sz","v":"v14.40.33810.00"}}})"));
        result = run("reg", "Requires runtime vcredist-x64 \"14.38\"", {});
        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        // a failing installer stops the run before any op; 3010 means "done, restart needed"
        result = run("fail", vc, R"({"installer_exit":{"vcredist-x64":1603}})");
        REQUIRE(!result.ok);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(result.error, "failed (exit code 1603)"),
                        (result.error).c_str());
        REQUIRE(!::updraft::test::FileInfo::exists(root + "/req-fail/app/d"));
        result = run("reboot", vc, R"({"installer_exit":{"vcredist-x64":3010}})");
        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        REQUIRE(result.rebootRequired);

        // checkRequirements: the same answers without running anything
        RunOptions runOptions = options(root + "/req-unmet");
        const auto st = Interpreter::checkRequirements(compile(script(vc + "\nRequires diskspace 10GB")), runOptions);

        UPDRAFT_COMPARE(st.size(), 2);
        REQUIRE((!st[0].met && st[0].willInstall));
        REQUIRE((!st[1].met && !st[1].willInstall));
    }

    void traceReportsEachInstruction()
    {
        struct TraceHost : Host
        {
            bool on = true;
            std::vector<TraceEvent> events;

            bool wantsTrace() const override { return on; }

            void trace(const TraceEvent& e) override { ::updraft::test::ListOps::append(events, { e }); }
        } host;

        const Program program = compile(R"(Name "T"
Version 1.0.0
InstallDir "$TEMP/t"
Var A
Section "s"
  StrCpy $A "one"
  ${If} $A == "two"
    StrCpy $A "never"
  ${EndIf}
  CreateDirectory "$INSTDIR/d"
  Rename "$INSTDIR/missing" "$INSTDIR/x"
SectionEnd
)");
        RunOptions runOptions = options(root + "/trace");
        runOptions.host = &host;
        const RunResult result = Interpreter::run(program, runOptions);

        REQUIRE((!result.ok && result.rolledBack));

        std::vector<std::string> seen;

        for (const TraceEvent& e : host.events)
        {
            ::updraft::test::ListOps::append(
                seen,
                {
                    ::updraft::base::Text::qtArg(
                      ::updraft::base::Text::qtArg(
                          ::updraft::base::Text::qtArg(
                              ::updraft::base::Text::qtArg(std::string("%1:%2:%3:%4"), std::to_string(e.line)), e.op),
                          std::string((e.ok) ? "1" : "0")),
                      std::to_string(e.journalRowsAfter - e.journalRowsBefore))
                });
        }

        UPDRAFT_COMPARE(
            seen, std::vector<std::string>({ "6:StrCpy:1:0", "7:If:0:0", "10:CreateDirectory:1:1", "11:Rename:0:0" }));
        REQUIRE((host.events[0].changed == std::vector<std::pair<std::string, std::string>>{ { "A", "one" } }));
        UPDRAFT_COMPARE(host.events[0].file, std::string("t.uds"));
        REQUIRE(host.events[0].vars.empty());
        UPDRAFT_COMPARE(host.events[3].vars.at("A"), std::string("one")); // all variables at the failure
        REQUIRE(host.events[3].error.find("does not exist") != std::string::npos);

        // off: no events (and no per-op snapshot)
        host.events.clear();
        host.on = false;

        RunOptions o2 = options(root + "/trace2");
        o2.host = &host;

        Interpreter::run(program, o2);
        REQUIRE(host.events.empty());
    }

    void lockedFileIsMovedAsideAndRemovedAfterRestart()
    {
        const std::string sb = root + "/locked1";
        const Program program = compile(kScript);
        const std::string target = sb + "/app/README.txt";

        REQUIRE(updraft::test::writeFile(target, "old running binary"));

        RunOptions runOptions = options(sb);

        runOptions.fault.busyPaths.push_back(target);

        const RunResult result = Interpreter::run(program, runOptions);

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        REQUIRE(result.rebootRequired);
        REQUIRE(::updraft::test::FileInfo(target + ".updraft-old-1").exists()); // old copy parked, still "locked"
        UPDRAFT_COMPARE(::updraft::test::File(target + ".updraft-old-1").size(), std::int64_t(18));
        UPDRAFT_COMPARE(::updraft::test::File(target).size(),
                        std::int64_t(7)); // "readme\n"                              // the new content is in place

        const auto matches = [](const std::string& w)
        {
            return w.find("after a restart") != std::string::npos;
        };

        UPDRAFT_COMPARE(int(std::ranges::count_if(result.warnings, matches)), 1);

        std::vector<std::string> kinds;

        for (const auto& e : result.installLog)
        {
            if (e.kind == "pending_delete")
            {
                ::updraft::test::ListOps::append(kinds, { e.target });
            }
        }

        UPDRAFT_COMPARE(kinds, std::vector<std::string>{ target + ".updraft-old-1" });

        // uninstall while still locked: the leftover stays (needs a restart) and the run reports it
        RunOptions currentOptions = options(sb);
        currentOptions.fault.busyPaths = { target, (target + ".updraft-old-1") };
        const RunResult un = Interpreter::uninstall(program, result.installLog, currentOptions);

        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        REQUIRE(un.rebootRequired);
        REQUIRE(::updraft::test::FileInfo(target + ".updraft-old-1").exists());
        REQUIRE(!::updraft::test::FileInfo(target).exists());

        // once nothing holds it, the pending delete is swept
        const RunResult un2 = Interpreter::uninstall(program, result.installLog, options(sb));

        REQUIRE_MESSAGE(un2.ok, (un2.error).c_str());
        REQUIRE(!::updraft::test::FileInfo(target + ".updraft-old-1").exists());
    }

    void failureAfterALockedSwapRestoresTheOriginalAndLeavesNoLeftovers()
    {
        const std::string sb = root + "/locked2";
        const Program program = compile(kScript);
        const std::string target = sb + "/app/README.txt";

        REQUIRE(updraft::test::writeFile(target, "old running binary"));

        const auto before = snapshot(sb);
        const RunResult dry = Interpreter::run(program, options(root + "/locked2-dry"));

        REQUIRE(dry.ok);

        for (int k = 0; k < dry.opsExecuted; ++k)
        {
            RunOptions runOptions = options(sb);

            runOptions.fault.busyPaths.push_back(target);
            runOptions.fault.failAtOp = k;

            const RunResult result = Interpreter::run(program, runOptions);

            REQUIRE_MESSAGE(!result.ok, (std::to_string(k)).c_str());
            REQUIRE_MESSAGE(result.rolledBack, (std::to_string(k)).c_str());
            UPDRAFT_COMPARE(snapshot(sb), before); // original content back, no *.updraft-old-* left
        }
    }

    void installsFilesWithModesAndLog()
    {
        const std::string sb = root + "/s1";
        const Program program = compile(kScript);
        UdsRunRecordingHost host;
        RunOptions runOptions = options(sb);
        runOptions.host = &host;
        const RunResult result = Interpreter::run(program, runOptions);

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
#ifndef _WIN32
        REQUIRE(::updraft::test::FileInfo(sb + "/app/bin/app").isExecutable());
#endif
        UPDRAFT_COMPARE(::updraft::test::File(sb + "/app/bin/lib/data.bin").size(), 5000);
        REQUIRE(::updraft::test::FileInfo(sb + "/app/empty/sub").isDir());
        REQUIRE(!::updraft::test::Dir(sb + "/backup").exists()); // pruned after commit
        REQUIRE((std::ranges::find(host.lines, "Section: Core") != host.lines.end()));
        REQUIRE(!result.installLog.empty());

        std::set<std::string> files;

        for (const auto& e : result.installLog)
        {
            if (e.kind == "file")
            {
                files.insert(e.target);
            }
        }

        REQUIRE(files.contains(sb + "/app/bin/app"));
        REQUIRE(files.contains(sb + "/app/settings.json"));
        REQUIRE(files.contains(sb + "/app/hello.txt"));

        // progress was reported and stays within bounds
        REQUIRE(!host.progressCalls.empty());

        for (const auto& pc : host.progressCalls)
        {
            REQUIRE(pc.first < pc.second);
        }
    }

    void textOps()
    {
        const std::string sb = root + "/s2";
        const Program program = compile(kScript);
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        ::updraft::test::File f(sb + "/app/config.ini");

        REQUIRE(f.open(::updraft::test::File::ReadOnly));

        const std::string ini = std::string(f.readAll());

        REQUIRE_MESSAGE(::updraft::base::Text::contains(ini, "[core]\nname=x\nlevel=5\n"), (ini).c_str());
        REQUIRE(::updraft::base::Text::contains(ini, "[extra]\nflag=on\n"));

        ::updraft::test::File j(sb + "/app/settings.json");

        REQUIRE(j.open(::updraft::test::File::ReadOnly));

        const auto ops = ::updraft::test::JsonOps::parse(j.readAll());

        UPDRAFT_COMPARE(int(ops["server"]["port"].asInt()), 8080);
        UPDRAFT_COMPARE(ops["server"]["hosts"][1].asString(), std::string("b"));
        UPDRAFT_COMPARE(ops["name"].asString(), std::string("Test App"));

        ::updraft::test::File h(sb + "/app/hello.txt");

        REQUIRE(h.open(::updraft::test::File::ReadOnly));
        UPDRAFT_COMPARE(std::string(h.readAll()), std::string("hello line1\nline2 sum=7 got=1.2.3"));
    }

    void iniEditingPreservesOtherContent()
    {
        const std::string sb = root + "/s3";

        REQUIRE(updraft::test::writeFile(sb + "/app/c.ini", "; comment\r\n[a]\r\nk1=1\r\n\r\n[b]\r\nk2=2\r\n"));

        const Program program = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  WriteINIStr "$INSTDIR/c.ini" "a" "k3" "3"
  WriteINIStr "$INSTDIR/c.ini" "A" "k1" "one"
  DeleteINIStr "$INSTDIR/c.ini" "b" "k2"
  ReadINIStr $0 "$INSTDIR/c.ini" "a" "K1"
  StrCpy $1 "$0"
  FileWrite "$INSTDIR/out.txt" "$1"
SectionEnd
)");
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        ::updraft::test::File f(sb + "/app/c.ini");

        REQUIRE(f.open(::updraft::test::File::ReadOnly));
        UPDRAFT_COMPARE(std::string(f.readAll()), std::string("; comment\r\n[a]\r\nk1=one\r\nk3=3\r\n\r\n[b]\r\n"));

        ::updraft::test::File o(sb + "/app/out.txt");

        REQUIRE(o.open(::updraft::test::File::ReadOnly));
        UPDRAFT_COMPARE(std::string(o.readAll()), std::string("one"));
    }

    void controlFlowAndCallbacks()
    {
        const std::string sb = root + "/s4";
        const Program program = compile(R"(
Product "t"
Name "t"
Version "2.0.0"
InstallDir "/unused"
Var order
Function .onInit
  StrCpy $order "init"
FunctionEnd
Function .onUpgrade
  StrCpy $order "$order,upgrade"
FunctionEnd
Function .onInstSuccess
  FileWrite "$INSTDIR/order.txt" "$order,success mode=$INSTALL_MODE prev=$PREV_VERSION"
FunctionEnd
Function add
  IntOp $0 $0 + $1
FunctionEnd
Section "s"
  StrCpy $0 0
  StrCpy $1 3
  ${ForEach} $2 1 4
    Call add
  ${EndForEach}
  ${If} $0 == 12
    StrCpy $order "$order,sum12"
  ${EndIf}
  StrCmp $0 12 ok bad
  bad:
  Abort "wrong"
  ok:
  ${While} $0 > 10
    IntOp $0 $0 - 1
  ${EndWhile}
  StrCpy $order "$order,w$0"
  ${If} "2.0.0" V> "1.9.9" && $PREV_VERSION V< "$VERSION"
    StrCpy $order "$order,newer"
  ${EndIf}
  ${If} ${Silent}
    StrCpy $order "$order,silent"
  ${EndIf}
  IfFileExists "$INSTDIR/nope" present gone
  gone:
  StrCpy $order "$order,absent"
  present:
SectionEnd
)");
        RunOptions runOptions = options(sb);
        runOptions.mode = "upgrade";
        runOptions.prevVersion = "1.0.0";
        const RunResult result = Interpreter::run(program, runOptions);

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        ::updraft::test::File f(sb + "/app/order.txt");

        REQUIRE(f.open(::updraft::test::File::ReadOnly));
        UPDRAFT_COMPARE(std::string(f.readAll()),
                        std::string("init,upgrade,sum12,w10,newer,silent,absent,success mode=upgrade prev=1.0.0"));
    }

    void sectionSelection()
    {
        const Program program = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "Core" CORE /required
  CreateDirectory "$INSTDIR/core"
SectionEnd
Section "Default"
  CreateDirectory "$INSTDIR/default"
SectionEnd
Section /o "Extra" EXTRA
  CreateDirectory "$INSTDIR/extra"
SectionEnd
)");

        auto dirs = [&](const std::string& sb, const std::function<void(RunOptions&)>& cfg) -> std::vector<std::string>
        {
            RunOptions runOptions = options(sb);

            cfg(runOptions);

            const RunResult result = Interpreter::run(program, runOptions);
            if (!result.ok)
            {
                return std::vector<std::string>{ "ERR " + result.error };
            }

            std::vector<std::string> list;

            for (const char* d : { "core", "default", "extra" })
            {
                if (::updraft::test::Dir(sb + "/app/" + d).exists())
                {
                    ::updraft::test::ListOps::append(list, { d });
                }
            }

            return list;
        };

        const auto changeNothing = [](RunOptions&) {};

        UPDRAFT_COMPARE(dirs(root + "/sel1", changeNothing), std::vector<std::string>({ "core", "default" }));

        const auto chooseExtra = [](RunOptions& o)
        {
            o.selectionGiven = true;
            o.selectedSections = { "extra" };
        };

        UPDRAFT_COMPARE(dirs(root + "/sel2", chooseExtra), std::vector<std::string>({ "core", "extra" }));

        const auto chooseBoth = [](RunOptions& o)
        {
            o.selectionGiven = true;
            o.selectedSections = { "Default", "EXTRA" };
        };

        UPDRAFT_COMPARE(dirs(root + "/sel3", chooseBoth), std::vector<std::string>({ "core", "default", "extra" }));
    }

    void messageBoxHeadlessUsesDefaultAndHostCanAnswer()
    {
        const Program program = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  MessageBox MB_YESNO "ok?" /SD IDNO IDYES yes IDNO no
  yes:
  FileWrite "$INSTDIR/r.txt" "yes"
  Goto end
  no:
  FileWrite "$INSTDIR/r.txt" "no"
  end:
SectionEnd
)");

        auto result = [&](const std::string& sb, const std::string& answer)
        {
            UdsRunRecordingHost host;
            host.boxAnswer = answer;
            RunOptions runOptions = options(sb);
            runOptions.host = &host;

            const RunResult runResult = Interpreter::run(program, runOptions);
            if (!runResult.ok)
            {
                return "ERR " + runResult.error;
            }

            ::updraft::test::File f(sb + "/app/r.txt");

            if (!f.open(::updraft::test::File::ReadOnly))
            {
                return std::string("NOFILE");
            }

            return std::string(f.readAll());
        };

        UPDRAFT_COMPARE(result(root + "/mb1", ""), std::string("no"));       // headless: /SD
        UPDRAFT_COMPARE(result(root + "/mb2", "IDYES"), std::string("yes")); // interactive host answers
    }

    void abortRollsBackAndRunsFailedCallback()
    {
        const std::string sb = root + "/s5";
        const Program program = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Function .onInstFailed
  DetailPrint "FAILED-CALLBACK"
FunctionEnd
Section "s"
  File "README.txt"
  Abort "nope"
SectionEnd
)");
        UdsRunRecordingHost host;
        RunOptions runOptions = options(sb);
        runOptions.host = &host;
        const RunResult result = Interpreter::run(program, runOptions);

        REQUIRE(!result.ok);
        REQUIRE(result.rolledBack);
        REQUIRE(::updraft::base::Text::contains(result.error, "nope"));
        UPDRAFT_COMPARE(result.errorLine, 11);
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/app")); // directories created by the run are gone too
        REQUIRE((std::ranges::find(host.lines, "FAILED-CALLBACK") != host.lines.end()));
        REQUIRE(result.installLog.empty());
    }

    void nofailContinuesAndSetsLastError()
    {
        const std::string sb = root + "/s6";
        const Program program = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  Delete "$INSTDIR/sub" /nofail
  CreateDirectory "$INSTDIR/sub"
  Delete "$INSTDIR/sub" /nofail
  FileWrite "$INSTDIR/e.txt" "[$LASTERROR]"
SectionEnd
)");
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        UPDRAFT_COMPARE(result.warnings.size(), 1);
        REQUIRE(::updraft::base::Text::contains(result.warnings[0], "is a directory"));

        ::updraft::test::File f(sb + "/app/e.txt");

        REQUIRE(f.open(::updraft::test::File::ReadOnly));
        UPDRAFT_COMPARE(std::string(f.readAll()), std::string("[1]"));
    }

    void quitKeepsWhatWasInstalled()
    {
        const std::string sb = root + "/s7";
        const Program program = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Function .onInstSuccess
  FileWrite "$INSTDIR/success.txt" "x"
FunctionEnd
Section "s"
  FileWrite "$INSTDIR/a.txt" "x"
  Quit
  FileWrite "$INSTDIR/b.txt" "x"
SectionEnd
)");
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE((result.ok && result.quit));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/app/a.txt"));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/app/b.txt"));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/app/success.txt"));
    }

    void cancelRollsBack()
    {
        const std::string sb = root + "/s8";
        const Program program = compile(kScript);
        UdsRunRecordingHost host;
        host.cancelAfter = 6;
        RunOptions runOptions = options(sb);
        runOptions.host = &host;
        const RunResult result = Interpreter::run(program, runOptions);

        REQUIRE((!result.ok && result.cancelled && result.rolledBack));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/app"));
    }

    void dryRunTouchesNothing()
    {
        const std::string sb = root + "/s9";
        const Program program = compile(kScript);

        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(sb + "/app"), "exists before the run");

        UdsRunRecordingHost host;
        RunOptions runOptions = options(sb);
        runOptions.dryRun = true;
        runOptions.host = &host;
        const RunResult result = Interpreter::run(program, runOptions);

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(sb + "/app"),
                        (::updraft::base::Text::join(::updraft::test::MapOps::keys(snapshot(sb)), ",") + "\n" +
                         ::updraft::base::Text::join(host.lines, "\n"))
                            .c_str());
        REQUIRE(result.installLog.empty());

        bool saw = false;

        for (const std::string& l : host.lines)
        {
            saw |= l.starts_with("[dry-run] File");
        }

        REQUIRE(saw);
    }

    void stepLimitStopsInfiniteLoops()
    {
        const Program program = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  loop:
  Goto loop
SectionEnd
)");
        RunOptions runOptions = options(root + "/loop");
        runOptions.maxSteps = 10000;
        const RunResult result = Interpreter::run(program, runOptions);

        REQUIRE(!result.ok);
        REQUIRE(::updraft::base::Text::contains(result.error, "step limit"));
    }

    void refusesScriptForAnotherOs()
    {
        CompileOptions compileOptions;
        compileOptions.target = *Target::parse(hostTarget().starts_with("linux") ? "windows-x64" : "linux-x64");
        const auto compiled = compileSource(
            "t.uds", "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nSectionEnd\n",
            compileOptions);
        RunOptions runOptions = options(root + "/foreign");
        const RunResult run = Interpreter::run(*compiled.program, runOptions);

        REQUIRE(!run.ok);
        REQUIRE(::updraft::base::Text::contains(run.error, "cannot run on"));
        runOptions.allowForeignTarget = true;
        REQUIRE(Interpreter::run(*compiled.program, runOptions).ok);
    }

    void fileOpRefusesTamperedPayload()
    {
        const std::string sb = root + "/s10";
        const Program program = compile(
            "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nFile \"README.txt\"\nSectionEnd\n");

        // the payload file changes after compilation
        const std::string copy = root + "/payload2";

        ::updraft::test::Dir().mkpath(copy);
        REQUIRE(updraft::test::writeFile(copy + "/README.txt", "TAMPERED\n"));

        RunOptions runOptions = options(sb);
        runOptions.payloadDir = copy;
        const RunResult result = Interpreter::run(program, runOptions);

        REQUIRE(!result.ok);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(result.error, "checksum"), (result.error).c_str());
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/app/README.txt"));
    }

    void fileOpRefusesSourceOutsidePayload()
    {
        Program program = compile(
            "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nFile \"README.txt\"\nSectionEnd\n");
        auto entries = program.sections[0].code[0].data;
        auto entry = entries[0];

        entry.set("src", "../outside.txt");
        ::updraft::test::JsonOps::setAt(entries, 0, entry);
        program.sections[0].code[0].data = entries;

        const RunResult result = Interpreter::run(program, options(root + "/s11"));

        REQUIRE(!result.ok);
        REQUIRE(::updraft::base::Text::contains(result.error, "not a relative payload path"));

#ifndef _WIN32
        // a symlink inside the payload pointing outside is refused as well
        const std::string evil = root + "/payload3";

        ::updraft::test::Dir().mkpath(evil);
        REQUIRE(updraft::test::writeFile(root + "/secret.txt", "secret"));
        REQUIRE(::updraft::test::File::link(root + "/secret.txt", evil + "/README.txt"));

        RunOptions runOptions = options(root + "/s12");
        runOptions.payloadDir = evil;
        const Program compiled = compile(
            "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nFile \"README.txt\"\nSectionEnd\n");
        const RunResult r2 = Interpreter::run(compiled, runOptions);

        REQUIRE(!r2.ok);
        REQUIRE(!::updraft::test::FileInfo::exists(root + "/s12/app/README.txt"));
#endif
    }

    void execOps()
    {
        const std::string sb = root + "/s13";
        const std::string cm = std::string(CMAKE_COMMAND_PATH);
        const Program program = compile(::updraft::base::Text::qtArg(std::string(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  ExecCapture '"%1" -E echo hello world' $0
  ExecWait '"%1" -E true' $1
  ExecWait '"%1" -E false' $2
  ExecWait '"%1" -E false' /nofail
  FileWrite "$INSTDIR/x.txt" "$0|$1|$2"
  ExecWait '"%1" -E false'
SectionEnd
)"),
                                                                     cm));
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE(!result.ok); // last ExecWait has no result var and fails
        REQUIRE_MESSAGE(::updraft::base::Text::contains(result.error, "exited with code"), (result.error).c_str());
        REQUIRE(result.rollback.irreversible.size() >= 1);              // Exec ops are reported, not pretended-undone
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/app/x.txt")); // but the file write was undone
    }

    void envBackendsUser()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("POSIX env backends");
#endif

        const std::string sb = root + "/s14";
        const Program program = compile(R"(
Product "acme"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  EnvSet user ACME_HOME "$INSTDIR"
  EnvPathAppend user "$INSTDIR/bin"
  EnvPathPrepend user "$INSTDIR/first"
  EnvPathAppend user "$INSTDIR/bin"
SectionEnd
)");
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        const std::string otherText = sb + "/home/.config/updraft/profile.d/acme.sh";
        ::updraft::test::File fh(otherText);

        REQUIRE(fh.open(::updraft::test::File::ReadOnly));

        const std::string text = std::string(fh.readAll());

        REQUIRE_MESSAGE(::updraft::base::Text::contains(text, "export ACME_HOME='" + sb + "/app'"), (text).c_str());
        UPDRAFT_COMPARE(::updraft::test::TextOps::count(text, sb + "/app/bin'"), 1);  // generated once, no duplicates
        UPDRAFT_COMPARE(::updraft::test::TextOps::count(text, sb + "/app/bin\""), 1); // and once in the model line
        REQUIRE(::updraft::base::Text::contains(text, "PATH=\"$PATH:$__updraft_d\""));

        // the generated file is valid shell and produces the right PATH
#ifndef _WIN32
        ::updraft::test::Process sh;

        sh.start("/bin/sh", { "-c", ". '" + otherText + "'; echo \"$ACME_HOME|$PATH\"" });
        REQUIRE(sh.waitForFinished(5000));

        const std::string out = ::updraft::base::Text::trimmed(std::string(sh.readAllStandardOutput()));

        REQUIRE_MESSAGE(out.starts_with(sb + "/app|" + sb + "/app/first:"), (out).c_str());
        REQUIRE(out.ends_with(":" + sb + "/app/bin"));
#endif
    }

    void envBackendsSystem()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("POSIX env backends");
#endif

        const std::string sb = root + "/s15";
        const Program program = compile(R"(
Product "acme"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  EnvPathAppend system "$INSTDIR/bin"
  ${If} ${IsLinux}
    EnvSet system FOO "bar baz"
  ${EndIf}
SectionEnd
)");
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        if (hostTarget().starts_with("macos"))
        {
            ::updraft::test::File f(sb + "/sys/etc/paths.d/updraft-acme");

            REQUIRE(f.open(::updraft::test::File::ReadOnly));
            UPDRAFT_COMPARE(std::string(f.readAll()), sb + "/app/bin\n");
        }
        else
        {
            REQUIRE(::updraft::test::FileInfo::exists(sb + "/sys/etc/profile.d/updraft-acme.sh"));
        }

        // macOS: system EnvSet is unsupported and fails cleanly
        const Program compiled = compile(
            "Product \"acme\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nEnvSet system FOO bar\nEnvSet bogus FOO bar\nSectionEnd\n");
        const RunResult r2 = Interpreter::run(compiled, options(root + "/s15b"));

        if (hostTarget().starts_with("macos"))
        {
            REQUIRE(::updraft::base::Text::contains(r2.error, "not supported on macOS"));
        }

        REQUIRE(!r2.ok);
    }

    // rollback identity: every op, every failure point

    void failAtEveryOpRestoresTheSandbox()
    {
        const Program program = compile(kScript);
        const std::string base = root + "/rb";

        auto seed = [&](const std::string& sb)
        {
            ::updraft::test::Dir(sb).removeRecursively();

            // pre-existing content that the script overwrites, edits, deletes or renames
            REQUIRE(updraft::test::writeFile(sb + "/app/bin/app", "OLD-APP\n",
                                             ::updraft::test::File::ReadOwner | ::updraft::test::File::WriteOwner));
            REQUIRE(updraft::test::writeFile(sb + "/app/config.ini", "[core]\nname=old\n[keep]\nx=1\n"));
            REQUIRE(updraft::test::writeFile(sb + "/app/settings.json", "{\"name\":\"old\",\"keep\":[1,2]}"));
            REQUIRE(updraft::test::writeFile(sb + "/app/old.cfg", "legacy"));
            REQUIRE(updraft::test::writeFile(sb + "/app/user.txt", "mine"));
            REQUIRE(updraft::test::writeFile(sb + "/home/.config/updraft/profile.d/acme.sh", "# pre-existing\n"));
            ::updraft::test::Dir().mkpath(sb + "/app/olddir/deep");
            REQUIRE(updraft::test::writeFile(sb + "/app/olddir/deep/f.txt", "f"));
        };

        // clean run to learn the op count
        const std::string ref = base + "/ref";

        seed(ref);

        const RunResult clean = Interpreter::run(program, options(ref));

        REQUIRE_MESSAGE(clean.ok, (clean.error).c_str());

        const int ops = clean.opsExecuted;

        REQUIRE(ops > 15);

        int checked = 0;

        for (int k = 0; k < ops; ++k)
        {
            const std::string sb = base + ::updraft::base::Text::qtArg(std::string("/k%1"), std::to_string(k));

            seed(sb);

            const auto before = snapshot(sb);
            RunOptions runOptions = options(sb);
            runOptions.fault.failAtOp = k;
            const RunResult result = Interpreter::run(program, runOptions);

            REQUIRE_MESSAGE(
                !result.ok,
                (::updraft::base::Text::qtArg(std::string("failAtOp %1 did not fail"), std::to_string(k))).c_str());
            REQUIRE_MESSAGE(
                result.rolledBack,
                (::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("op %1: %2"), std::to_string(k)),
                                              ::updraft::base::Text::join(result.rollback.warnings, "; ")))
                    .c_str());
            REQUIRE_MESSAGE(result.rollback.warnings.empty(),
                            (::updraft::base::Text::join(result.rollback.warnings, "; ")).c_str());

            const auto after = snapshot(sb);
            if (before != after)
            {
                FAIL((::updraft::base::Text::qtArg(
                          ::updraft::base::Text::qtArg(std::string("sandbox differs after failure at op %1:\n%2"),
                                                       std::to_string(k)),
                          ::updraft::base::Text::join(differences(before, after), std::string(1, '\n'))))
                         .c_str());
            }

            REQUIRE(result.installLog.empty());
            ++checked;
            ::updraft::test::Dir(sb).removeRecursively();
        }

        UPDRAFT_COMPARE(checked, ops);
    }

    // Crash at every op (before and after its effect) and at every journal row, then "restart": a brand new
    // StateDb connection on the same file plus the agent's backup directory is all recovery gets.

    void crashThenRecoverFromTheDatabase()
    {
        const Program program = compile(kScript);
        const std::string base = root + "/cr";

        auto seed = [&](const std::string& sb)
        {
            ::updraft::test::Dir(sb).removeRecursively();
            REQUIRE(updraft::test::writeFile(sb + "/app/bin/app", "OLD-APP\n",
                                             ::updraft::test::File::ReadOwner | ::updraft::test::File::WriteOwner));
            REQUIRE(updraft::test::writeFile(sb + "/app/config.ini", "[core]\nname=old\n"));
            REQUIRE(updraft::test::writeFile(sb + "/app/old.cfg", "legacy"));
            REQUIRE(updraft::test::writeFile(sb + "/app/user.txt", "mine"));
            ::updraft::test::Dir().mkpath(sb + "/app/olddir/deep");
            REQUIRE(updraft::test::writeFile(sb + "/app/olddir/deep/f.txt", "f"));
            ::updraft::test::Dir().mkpath(sb + "/home");
        };

        const std::string ref = base + "/ref";

        seed(ref);

        const RunResult clean = Interpreter::run(program, options(ref));

        REQUIRE(clean.ok);
        REQUIRE(clean.journalRows > clean.opsExecuted / 2);

        enum Mode
        {
            AfterOp,
            BeforeOp,
            AtRow
        };

        int sweeps = 0;

        for (const Mode mode : { AfterOp, BeforeOp, AtRow })
        {
            const int points = mode == AtRow ? clean.journalRows : clean.opsExecuted;
            for (int k = 0; k < points; ++k)
            {
                FaultInjection fault;

                if (mode == AtRow)
                {
                    fault.crashAtRow = k;
                }
                else
                {
                    fault.crashAtOp = k;
                    fault.crashBeforeExecute = mode == BeforeOp;
                }

                const std::string sb =
                    base + ::updraft::base::Text::qtArg(
                               ::updraft::base::Text::qtArg(std::string("/%1_%2"), std::to_string(int(mode))),
                               std::to_string(k));

                seed(sb);
                crashAndRecover(program, sb, fault, { std::to_string(int(mode)), std::to_string(k) });
                ++sweeps;
            }
        }

        UPDRAFT_COMPARE(sweeps, 2 * clean.opsExecuted + clean.journalRows);
    }

    void lostBackupIsReportedNotHidden()
    {
        const std::string sb = root + "/lost";

        REQUIRE(updraft::test::writeFile(sb + "/app/data.txt", "ORIGINAL"));

        const Program program = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  FileWrite "$INSTDIR/data.txt" "NEW"
  Abort "stop"
SectionEnd
)");
        StateDb db;

        REQUIRE(db.open((sb + "-state.db")));

        const int job = db.createJob("t", "install", "", "1.0.0");
        StateJournalSink sink(&db, job);
        RunOptions runOptions = options(sb);
        runOptions.journalSink = &sink;
        runOptions.backupDir = Journal::backupDirFor((sb + "-state"), job);
        runOptions.autoRollback = false;

        REQUIRE(!Interpreter::run(program, runOptions).ok);
        ::updraft::test::Dir(runOptions.backupDir).removeRecursively(); // e.g. the disk lost them

        const RollbackReport rep = recoverJob(&db, job, runOptions.backupDir);

        REQUIRE(!rep.ok);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(::updraft::base::Text::join(rep.warnings, " "), "missing"),
                        (::updraft::base::Text::join(rep.warnings, "; ")).c_str());
    }

    void persistentJournalRequiresADurableBackupDir()
    {
        const Program program =
            compile("Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nSectionEnd\n");
        StateDb db;

        REQUIRE(db.open((root + "/dur-state.db")));

        StateJournalSink sink(&db, db.createJob("t", "install", "", "1.0.0"));
        RunOptions runOptions = options(root + "/dur");
        runOptions.journalSink = &sink;

        runOptions.backupDir.clear();

        const RunResult result = Interpreter::run(program, runOptions);

        REQUIRE(!result.ok);
        REQUIRE(::updraft::base::Text::contains(result.error, "backupDir"));
    }

    void fileNamesContainingDoubleDotsAreFine()
    {
        const std::string pl = root + "/payload-dots";

        REQUIRE(updraft::test::writeFile(pl + "/v1..2.txt", "dots"));

        CompileOptions compileOptions;
        compileOptions.target = *Target::parse(hostTarget());
        compileOptions.payloadDir = pl;
        const auto cr = compileSource(
            "t.uds",
            "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nFile \"v1..2.txt\"\nSectionEnd\n",
            compileOptions);

        REQUIRE(cr.ok());

        RunOptions runOptions = options(root + "/dots");
        runOptions.payloadDir = pl;
        const RunResult result = Interpreter::run(*cr.program, runOptions);

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        REQUIRE(::updraft::test::FileInfo::exists(root + "/dots/app/v1..2.txt"));
    }

    void bigFolderInOneStepReportsBytes()
    {
        // `File /r` of a folder is one op: without byte progress the bar would freeze for the whole copy
        const std::string pl = root + "/payload-big";
        std::string mib(1 << 20, 'x');

        REQUIRE(updraft::test::writeFile(pl + "/data/a.bin", ::updraft::test::TextOps::repeated(mib, 6)));
        REQUIRE(updraft::test::writeFile(pl + "/data/b.bin", ::updraft::test::TextOps::repeated(mib, 2)));

        CompileOptions compileOptions;
        compileOptions.target = *Target::parse(hostTarget());
        compileOptions.payloadDir = pl;
        const auto cr = compileSource(
            "t.uds",
            "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/x\"\nSection \"s\"\nSetOutPath \"$INSTDIR\"\nFile /r \"data\"\nSectionEnd\n",
            compileOptions);

        REQUIRE(cr.ok());

        RunOptions runOptions = options(root + "/big");
        runOptions.payloadDir = pl;
        UdsRunRecordingHost host;
        runOptions.host = &host;
        const RunResult result = Interpreter::run(*cr.program, runOptions);

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        REQUIRE(!host.steps.empty());

        const std::int64_t total = 8 << 20;

        for (int i = 0; i < std::ssize(host.steps); ++i)
        {
            UPDRAFT_COMPARE(host.steps[i].total, total);

            if (i)
            {
                REQUIRE(host.steps[i].done >= host.steps[i - 1].done);
            }
        }

        UPDRAFT_COMPARE(host.steps.back().done, total); // always ends at 100%
        REQUIRE(!host.steps.back().item.empty());
    }

    void uninstallRestoresTheSandboxAndKeepsUserFiles()
    {
        const std::string sb = root + "/un1";

        ::updraft::test::Dir().mkpath(sb + "/home");

        const Program program = compile(kScript);
        const auto pristine = snapshot(sb);
        const RunResult inst = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(inst.ok, (inst.error).c_str());
        REQUIRE(snapshot(sb) != pristine);

        // a file the user added to a directory we created must survive
        REQUIRE(updraft::test::writeFile(sb + "/app/bin/lib/user-notes.txt", "keep me"));

        const RunResult un = Interpreter::uninstall(program, inst.installLog, options(sb));

        REQUIRE_MESSAGE(un.installLog.empty(), "an uninstall result must not carry an install log");
        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/app/bin/lib/user-notes.txt"));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/app/bin/app"));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/app/settings.json"));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/home/.config/updraft/profile.d/acme.sh"));

        bool warned = false;

        for (const std::string& w : un.warnings)
        {
            warned |= ::updraft::base::Text::contains(w, "left") && ::updraft::base::Text::contains(w, "lib");
        }

        REQUIRE_MESSAGE(warned, (::updraft::base::Text::join(un.warnings, "\n")).c_str());

        // without the stray file everything is gone again
        ::updraft::test::File::remove(sb + "/app/bin/lib/user-notes.txt");

        const RunResult un2 = Interpreter::uninstall(program, inst.installLog, options(sb));

        REQUIRE_MESSAGE(un2.ok, (un2.error).c_str());
        UPDRAFT_COMPARE(snapshot(sb), pristine);
    }

    void uninstallRunsCallbacksAndUnwindsOnFailure()
    {
        const std::string sb = root + "/un2";
        const Program program = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Function un.onUninstall
  FileWrite "$INSTDIR/marker.txt" "m"
  Abort "refuse"
FunctionEnd
Section "s"
  FileWrite "$INSTDIR/a.txt" "a"
SectionEnd
)");
        const RunResult inst = Interpreter::run(program, options(sb));

        REQUIRE(inst.ok);

        const auto before = snapshot(sb);
        const RunResult un = Interpreter::uninstall(program, inst.installLog, options(sb));

        REQUIRE(!un.ok);
        REQUIRE(un.rolledBack);
        UPDRAFT_COMPARE(snapshot(sb), before); // the script's own marker file was rolled back as well
    }

    void uninstallFailureAtEveryStepRestoresState()
    {
        const std::string base = root + "/un3";
        const Program program = compile(kScript);
        const std::string ref = base + "/ref";

        ::updraft::test::Dir().mkpath(ref + "/home");

        const RunResult inst = Interpreter::run(program, options(ref));

        REQUIRE(inst.ok);

        const int n = int(inst.installLog.size());

        REQUIRE(n > 5);

        for (int k = 0; k < n; ++k)
        {
            const std::string sb = base + ::updraft::base::Text::qtArg(std::string("/k%1"), std::to_string(k));

            ::updraft::test::Dir().mkpath(sb + "/home");

            const RunResult i2 = Interpreter::run(program, options(sb));

            REQUIRE(i2.ok);

            const auto before = snapshot(sb);
            RunOptions runOptions = options(sb);
            runOptions.fault.failAtOp = k;
            const RunResult un = Interpreter::uninstall(program, i2.installLog, runOptions);

            REQUIRE_MESSAGE(!un.ok, (::updraft::base::Text::qtArg(std::string("k=%1"), std::to_string(k))).c_str());
            UPDRAFT_COMPARE(snapshot(sb), before);
            ::updraft::test::Dir(sb).removeRecursively();
        }
    }

    void chmodSymlinkRenameCopyDelete()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("POSIX ops");
#endif

        const std::string sb = root + "/ops1";
        const Program program = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  FileWrite "$INSTDIR/a.txt" "alpha"
  Chmod "$INSTDIR/a.txt" 0600
  Rename "$INSTDIR/a.txt" "$INSTDIR/sub/b.txt"
  CopyFiles "$INSTDIR/sub/b.txt" "$INSTDIR/copy.txt"
  CreateDirectory "$INSTDIR/tree/x"
  FileWrite "$INSTDIR/tree/x/f.txt" "f"
  CopyFiles /r "$INSTDIR/tree" "$INSTDIR/tree2"
  Symlink "sub/b.txt" "$INSTDIR/link"
  Delete "$INSTDIR/copy.txt"
  RMDir /r "$INSTDIR/tree"
SectionEnd
)");
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/app/a.txt"));
        UPDRAFT_COMPARE(int(::updraft::test::FileInfo(sb + "/app/sub/b.txt").permissions() & 0x7077),
                        int(::updraft::test::File::ReadOwner | ::updraft::test::File::WriteOwner));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/app/copy.txt"));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/app/tree"));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/app/tree2/x/f.txt"));
        REQUIRE(::updraft::test::FileInfo(sb + "/app/link").isSymLink());
        UPDRAFT_COMPARE(::updraft::test::File::symLinkTarget(sb + "/app/link"), sb + "/app/sub/b.txt");

        // the install log forgot things that no longer exist
        for (const auto& e : result.installLog)
        {
            REQUIRE_MESSAGE(updraft::uds::Files::existsAny(e.target), (e.kind + " " + e.target).c_str());
        }
    }

    void dangerousRmdirRefused()
    {
        const std::string sb = root + "/ops2";
        const Program program = compile(
            "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/unused\"\nSection \"s\"\nRMDir /r \"/\"\nSectionEnd\n");
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE(!result.ok);
        REQUIRE(::updraft::base::Text::contains(result.error, "refusing"));
    }

    void fileReplaceAndJsonErrors()
    {
        const std::string sb = root + "/ops3";

        REQUIRE(updraft::test::writeFile(sb + "/app/t.txt", "a-b-a"));
        REQUIRE(updraft::test::writeFile(sb + "/app/bad.json", "{oops"));

        const Program program = compile(R"(
Product "t"
Name "t"
Version "1.0.0"
InstallDir "/unused"
Section "s"
  FileReplace "$INSTDIR/t.txt" "a" "XY"
  JsonGet $0 "$INSTDIR/bad.json" "x"
  FileWrite "$INSTDIR/lasterr.txt" "$LASTERROR"
  JsonSet "$INSTDIR/bad.json" "x" "1"
SectionEnd
)");
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE(!result.ok);
        REQUIRE(::updraft::base::Text::contains(result.error, "not valid JSON"));

        ::updraft::test::File f(sb + "/app/t.txt");

        REQUIRE(f.open(::updraft::test::File::ReadOnly));
        UPDRAFT_COMPARE(std::string(f.readAll()), std::string("a-b-a")); // rolled back
    }
};

const char* TstUdsRun::kScript = R"(
Product "acme"
Name "Test App"
Version "1.2.3"
InstallDir "/unused"
Var tmp

Function .onInit
  DetailPrint "init"
FunctionEnd

Section "Core" CORE /required
  SetOutPath "$INSTDIR"
  File /r "bin"
  File "README.txt"
  File "config.ini"
  File /r "empty"
  WriteINIStr "$INSTDIR/config.ini" "core" "level" "5"
  WriteINIStr "$INSTDIR/config.ini" "extra" "flag" "on"
  JsonSet "$INSTDIR/settings.json" "name" "$NAME"
  JsonSet "$INSTDIR/settings.json" "server.port" "json:8080"
  JsonSet "$INSTDIR/settings.json" "server.hosts[0]" "a"
  JsonSet "$INSTDIR/settings.json" "server.hosts[1]" "b"
  IntOp $0 3 + 4
  JsonGet $1 "$INSTDIR/settings.json" "name"
  ReadINIStr $2 "$INSTDIR/config.ini" "core" "name"
  StrCpy $tmp "$VERSION"
  FileWrite "$INSTDIR/hello.txt" "hello line1$\nline2 sum=$0 got=$tmp"
  ${If} ${FileExists} "$INSTDIR/old.cfg"
    Rename "$INSTDIR/old.cfg" "$INSTDIR/old.cfg.bak"
  ${EndIf}
  ${If} ${DirExists} "$INSTDIR/olddir"
    RMDir /r "$INSTDIR/olddir"
  ${EndIf}
  Delete "$INSTDIR/user.txt"
  ${If} ${IsMacOS}
    Chmod "$INSTDIR/bin/app" 0755
  ${EndIf}
  ${If} ${IsWindows}
    DetailPrint "no POSIX env snippets on Windows"
  ${Else}
    EnvSet user ACME_HOME "$INSTDIR"
    EnvPathAppend user "$INSTDIR/bin"
  ${EndIf}
  CreateDirectory "$INSTDIR/logs/archive"
  ${If} ${IsMacOS}
    Symlink "$INSTDIR/bin/app" "$HOME/.local/bin/acme"
  ${EndIf}
  ${If} ${IsLinux}
    Symlink "$INSTDIR/bin/app" "$HOME/.local/bin/acme"
  ${EndIf}
SectionEnd

Section /o "Extras" EXTRAS
  CopyFiles "$INSTDIR/README.txt" "$INSTDIR/docs/README.copy"
SectionEnd
)";

UPDRAFT_CASE(TstUdsRun, requirementsAreCheckedBeforeAnything)
UPDRAFT_CASE(TstUdsRun, traceReportsEachInstruction)
UPDRAFT_CASE(TstUdsRun, lockedFileIsMovedAsideAndRemovedAfterRestart)
UPDRAFT_CASE(TstUdsRun, failureAfterALockedSwapRestoresTheOriginalAndLeavesNoLeftovers)
UPDRAFT_CASE(TstUdsRun, installsFilesWithModesAndLog)
UPDRAFT_CASE(TstUdsRun, textOps)
UPDRAFT_CASE(TstUdsRun, iniEditingPreservesOtherContent)
UPDRAFT_CASE(TstUdsRun, controlFlowAndCallbacks)
UPDRAFT_CASE(TstUdsRun, sectionSelection)
UPDRAFT_CASE(TstUdsRun, messageBoxHeadlessUsesDefaultAndHostCanAnswer)
UPDRAFT_CASE(TstUdsRun, abortRollsBackAndRunsFailedCallback)
UPDRAFT_CASE(TstUdsRun, nofailContinuesAndSetsLastError)
UPDRAFT_CASE(TstUdsRun, quitKeepsWhatWasInstalled)
UPDRAFT_CASE(TstUdsRun, cancelRollsBack)
UPDRAFT_CASE(TstUdsRun, dryRunTouchesNothing)
UPDRAFT_CASE(TstUdsRun, stepLimitStopsInfiniteLoops)
UPDRAFT_CASE(TstUdsRun, refusesScriptForAnotherOs)
UPDRAFT_CASE(TstUdsRun, fileOpRefusesTamperedPayload)
UPDRAFT_CASE(TstUdsRun, fileOpRefusesSourceOutsidePayload)
UPDRAFT_CASE(TstUdsRun, execOps)
UPDRAFT_CASE(TstUdsRun, envBackendsUser)
UPDRAFT_CASE(TstUdsRun, envBackendsSystem)
UPDRAFT_CASE(TstUdsRun, failAtEveryOpRestoresTheSandbox)
UPDRAFT_CASE(TstUdsRun, crashThenRecoverFromTheDatabase)
UPDRAFT_CASE(TstUdsRun, lostBackupIsReportedNotHidden)
UPDRAFT_CASE(TstUdsRun, persistentJournalRequiresADurableBackupDir)
UPDRAFT_CASE(TstUdsRun, fileNamesContainingDoubleDotsAreFine)
UPDRAFT_CASE(TstUdsRun, bigFolderInOneStepReportsBytes)
UPDRAFT_CASE(TstUdsRun, uninstallRestoresTheSandboxAndKeepsUserFiles)
UPDRAFT_CASE(TstUdsRun, uninstallRunsCallbacksAndUnwindsOnFailure)
UPDRAFT_CASE(TstUdsRun, uninstallFailureAtEveryStepRestoresState)
UPDRAFT_CASE(TstUdsRun, chmodSymlinkRenameCopyDelete)
UPDRAFT_CASE(TstUdsRun, dangerousRmdirRefused)
UPDRAFT_CASE(TstUdsRun, fileReplaceAndJsonErrors)
