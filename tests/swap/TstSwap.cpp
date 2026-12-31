// Self-update hand-off (updraft-swap): healthy, unhealthy and failed updates, and a crash at every phase. After any of
// them, resuming must leave the machine wholly on the old version or wholly on the new one - never a mix.
#include "support/Dir.h"
#include "support/DirIterator.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/ListOps.h"
#include "support/Log.h"
#include "support/MapOps.h"
#include "support/Process.h"
#include "support/Sys.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/package/Package.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/swap/FileJournalSink.h"
#include "updraft/swap/Phase.h"
#include "updraft/swap/Phases.h"
#include "updraft/swap/SwapDir.h"
#include "updraft/swap/SwapFaults.h"
#include "updraft/swap/SwapPlan.h"
#include "updraft/swap/SwapRunner.h"
#include "updraft/swap/SwapState.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Target.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::selfswap;
using updraft::test::readAll;
using updraft::test::writeFile;

namespace
{

std::string hostTarget()
{
#if defined(__APPLE__)
    return ::updraft::test::Sys::cpuArchitecture() == "arm64" ? std::string("macos-arm64") : std::string("macos-x64");
#elif defined(_WIN32)
    return std::string("windows-x64");
#else
    return std::string("linux-x64");
#endif
}

// Every file below a world's sys dir; contents with the world's own path made neutral (install records hold paths), and
// so the hash of the log beside it, if it is the right one.
std::map<std::string, std::string> snapshot(const std::string& dir)
{
    const std::string world = ::updraft::test::FileInfo(dir).absolutePath();
    std::map<std::string, std::string> m;

    ::updraft::test::DirIterator it(
        dir, ::updraft::test::Dir::Files | ::updraft::test::Dir::Hidden | ::updraft::test::Dir::NoDotAndDotDot,
        ::updraft::test::DirIterator::Subdirectories);
    while (it.hasNext())
    {
        const std::string next = it.next();
        std::string text = readAll(next);

        if (const std::string log = next.ends_with("/.updraft/state.json")
                                        ? readAll(next.substr(0, next.rfind('/')) + "/install-log.json")
                                        : std::string();
            !log.empty())
        {
            text = ::updraft::base::Text::replaceAll(text, ::updraft::base::Crypto::sha256Hex(log), "<THE LOG'S HASH>");
        }

        m.insert_or_assign(::updraft::test::TextOps::mid(next, dir.size()),
                           ::updraft::base::Text::replaceAll(text, world, "<WORLD>"));
    }

    return m;
}

}

namespace reference
{

// The install-log JSON as the Qt code wrote and read it (core/JournalTypes.h before the std port).

} // namespace reference

class TstSwap
{
    ::updraft::test::TempDir m_dir;
    std::string root;
    std::string v1;
    std::string v2;
    std::string broken;

    std::string build(const std::string& version, const std::map<std::string, std::string>& files,
                      const std::string& extra, const std::string& tag = {})
    {
        const std::string payload = root + "/payload-" + version + tag;

        for (auto it = files.cbegin(); it != files.cend(); ++it)
        {
            if (!writeFile(payload + "/bin/" + it->first, it->second))
            {
                return {};
            }
        }

        const std::string src = ::updraft::test::TextOps::args(std::string(R"(Product "agent"
Name "Agent"
Version "%1"
InstallDir "$HOME/agent"
Section "Core" CORE /required
  SetOutPath "$INSTDIR"
  File /r "bin"
  FileWrite "$INSTDIR/version.txt" "%1"
  EnvSet user AGENT_VERSION "%1"
%2
SectionEnd
)"),
                                                               { version, extra });
        uds::CompileOptions co;
        co.target = *uds::Target::parse(hostTarget());
        co.payloadDir = payload;
        const auto compiled = uds::compileSource("agent.uds", src, co);

        if (!compiled.ok())
        {
            ::updraft::test::Log::warning()
                << (compiled.diagnostics.empty() ? std::string() : compiled.diagnostics.front().toString());
            return {};
        }

        const std::string out = root + "/agent-" + version + tag + ".upkg";

        if (!pkg::Package::build(out, { 1, "agent", version, std::string(hostTarget()) }, compiled.program->dump(), {},
                                 std::string(payload)))
        {
            return {};
        }

        return out;
    }

    struct World
    {
        std::string sys;
        std::string inst;
        std::string swap;
        uds::SystemContext ctx;
    };

    // A machine with v1 installed (committed), and a swap directory planned for `pkg`.
    World world(const std::string& name, const std::string& pkg, bool healthy, const std::string& first = {})
    {
        World currentWorld;
        currentWorld.sys = root + "/" + name + "/sys";
        currentWorld.ctx = uds::SystemContext::sandbox(currentWorld.sys);
        currentWorld.inst = currentWorld.ctx.home + "/agent";
        currentWorld.swap = root + "/" + name + "/state/swap";
        setup::SetupOptions so;
        so.package = first.empty() ? v1 : first;
        so.instDir = currentWorld.inst;
        so.silent = true;
        so.systemOverride = currentWorld.ctx;

        setup::SetupSession session(so);
        std::string err;
        if (!session.load(&err) || !session.install(nullptr).ok)
        {
            ::updraft::test::Log::fatal("cannot install v1: %s", err.c_str());
        }

        ::updraft::test::Dir().mkpath(currentWorld.swap);

        SwapPlan plan;
        plan.product = "agent";
        plan.package = pkg;
        plan.instDir = currentWorld.inst;
        plan.from = "1.0.0";
        plan.to = "2.0.0";
        plan.mode = "upgrade";
        plan.system = currentWorld.ctx;
        plan.confirmTimeoutMs = 1500;
        plan.waitExitMs = 2000;
        plan.restartCommand = healthy ? std::vector<std::string>
        {
            CMAKE_COMMAND_PATH, "-E", "touch", SwapDir(currentWorld.swap).confirmed()
        }
                                      : std::vector<std::string>{ CMAKE_COMMAND_PATH, "-E", "true" };
        plan.stopCommand = { CMAKE_COMMAND_PATH, "-E", "true" };

        if (std::string planErr; !SwapDir(currentWorld.swap).writePlan(plan, &planErr))
        {
            ::updraft::test::Log::fatal("plan: %s", planErr.c_str());
        }

        return currentWorld;
    }

    // relative trees of a clean v1 / v2 machine
    std::map<std::string, std::string> m_old;
    std::map<std::string, std::string> m_new;

    void checkClean(const World& w)
    {
        REQUIRE_MESSAGE((!::updraft::test::FileInfo::exists(SwapDir(w.swap).backup()) ||
                         ::updraft::test::Dir(SwapDir(w.swap).backup()).isEmpty()),
                        "backups left behind");
        REQUIRE_MESSAGE(FileJournalSink(SwapDir(w.swap).journal()).load().empty(), "journal left behind");
    }

public:
    void systemContextRoundTripsEveryField()
    {
        uds::SystemContext context;
        int n = 0;

        for (const auto& f : uds::SystemContext::fields())
        {
            context.*f.member = "/f" + std::to_string(++n) + "/\u00e9";
        }

        UPDRAFT_COMPARE(n, 13); // fields() lists every member (SystemContext.cpp asserts it)
        REQUIRE(SwapPlan::systemFromJson(SwapPlan::systemToJson(context)) == context);
    }

    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = ::updraft::test::FileInfo(m_dir.path()).canonicalFilePath();
        v1 = build(
            "1.0.0",
            { { "app.txt", "one" }, { "old-only.txt", "gone in 2" }, { "lib/core.bin", std::string(3000, 'a') } }, {});
        v2 = build("2.0.0",
                   { { "app.txt", "two" }, { "new-only.txt", "new in 2" }, { "lib/core.bin", std::string(4000, 'b') } },
                   {});
        broken = build("2.0.0", { { "app.txt", "two" } }, "  Abort \"broken build\"", "-broken");
        REQUIRE((!v1.empty() && !v2.empty() && !broken.empty()));

        // reference trees
        const World currentWorld = world("ref-old", v1, true);

        m_old = snapshot(currentWorld.sys);

        setup::SetupOptions so;
        so.package = v2;
        so.instDir = currentWorld.inst;
        so.silent = true;
        so.systemOverride = currentWorld.ctx;
        setup::SetupSession session(so);

        session.setMode("upgrade", "1.0.0");

        std::string err;

        REQUIRE(session.load(&err));

        const auto r2 = session.install(nullptr);

        REQUIRE_MESSAGE(r2.ok, (r2.error).c_str());
        m_new = snapshot(currentWorld.sys);
        REQUIRE(m_old != m_new);
        REQUIRE(::updraft::test::MapOps::value(m_new, "/home/agent/bin/app.txt") == "two");
    }

    void healthyUpdateIsCommitted()
    {
        const World currentWorld = world("healthy", v2, true);
        const SwapState state = SwapRunner(currentWorld.swap).run();

        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("committed"));
        UPDRAFT_COMPARE(snapshot(currentWorld.sys), m_new);
        REQUIRE(!state.installLog.empty());
        UPDRAFT_COMPARE(SwapDir(currentWorld.swap).readState()->phase, Phase::Committed);
        checkClean(currentWorld);
    }

    // Updraft Setup installs the agent and more in one folder; after an update of the agent alone, uninstalling still
    // takes all of it.
    void recordOfALargerSetupStays()
    {
        const std::string setup =
            build("1.0.0", { { "app.txt", "one" } },
                  "SectionEnd\nSection \"Window\" WINDOW\n  FileWrite \"$INSTDIR/window.txt\" \"w\"", "-setup");

        REQUIRE(!setup.empty());

        const World currentWorld = world("larger", v2, true, setup);
        const std::string record = currentWorld.inst + "/.updraft/program.udsc";
        const std::string before = readAll(record);

        UPDRAFT_COMPARE(Phases::name(SwapRunner(currentWorld.swap).run().phase), std::string("committed"));
        UPDRAFT_COMPARE(readAll(currentWorld.inst + "/bin/app.txt"), std::string("two"));
        REQUIRE((!before.empty() && readAll(record) == before));
    }

    void unconfirmedUpdateIsRolledBack()
    {
        const World currentWorld = world("unhealthy", v2, false);
        const SwapState state = SwapRunner(currentWorld.swap).run();

        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("rolledBack"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(state.error, "did not confirm"), (state.error).c_str());
        UPDRAFT_COMPARE(snapshot(currentWorld.sys), m_old);
        REQUIRE(state.installLog.empty());
        checkClean(currentWorld);
    }

    void failingInstallIsRolledBack()
    {
        const World currentWorld = world("broken", broken, true);
        const SwapState state = SwapRunner(currentWorld.swap).run();

        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("rolledBack"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(state.error, "broken build"), (state.error).c_str());
        UPDRAFT_COMPARE(snapshot(currentWorld.sys), m_old);
        checkClean(currentWorld);
    }

    void packageReplacedAfterPlanningIsRefused()
    {
        const std::string pkg = root + "/swapped.upkg";

        ::updraft::test::File::remove(pkg);
        REQUIRE(::updraft::test::File::copy(v2, pkg));

        const World currentWorld = world("swapped", pkg, true);
        SwapPlan plan = *SwapDir(currentWorld.swap).readPlan(nullptr);
        ::updraft::test::File f(v2);

        REQUIRE(f.open(::updraft::test::File::ReadOnly));
        plan.sha256 =
            ::updraft::base::Crypto::toHex(::updraft::base::Crypto::sha256(f.readAll())); // what the manifest signed
        REQUIRE(SwapDir(currentWorld.swap).writePlan(plan, nullptr));
        ::updraft::test::File::remove(pkg);
        REQUIRE(::updraft::test::File::copy(broken, pkg)); // replaced after the agent checked it

        const SwapState state = SwapRunner(currentWorld.swap).run();

        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("rolledBack"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(state.error, "SHA-256"), (state.error).c_str());
        UPDRAFT_COMPARE(snapshot(currentWorld.sys), m_old);
    }

#ifndef _WIN32
    void untrustedSwapDirectoryIsNotFollowed()
    {
        const World currentWorld = world("open", v2, true);

        ::updraft::test::File::setPermissions(
            currentWorld.swap, ::updraft::test::File::Permissions(0x7777)); // anyone could have written the plan

        const SwapState state = SwapRunner(currentWorld.swap).run();

        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("failed"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(state.error, "untrusted"), (state.error).c_str());
        UPDRAFT_COMPARE(snapshot(currentWorld.sys), m_old);
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(SwapDir(currentWorld.swap).state()),
                        "nothing may be written into an untrusted directory");
        REQUIRE(!::updraft::test::FileInfo::exists(
            SwapDir(currentWorld.swap).confirmed())); // and no command from the plan was run
    }
#endif

    // apt-get and dpkg as shell scripts, with the same text files as msi_stand_in.cpp for packages. After a "9" apt-get
    // does nothing any more, like the real one after a dpkg that was cut short.
    static std::string aptStandIn(const std::string& folder)
    {
        const std::string text =
            "#!/bin/sh\nfor f; do :; done\n{ read -r at; read -r is; read -r code; } < \"$f\"\n"
            "echo \"${0##*/} self=$UPDRAFT_SELF_UPDATE $*\" | sed \"s|/[^ ]*/||g\" >> \"$at.calls\"\n";
        const std::string apt = folder + "/apt-get";

        REQUIRE(writeFile(apt, text + "[ -e \"$at.cut\" ] && exit 100\n[ \"$code\" = 9 ] && touch \"$at.cut\" && "
                                      "echo 5 > \"$at\" && exit 100\nprintf %s \"$is\" > \"$at\"\n"));
        REQUIRE(writeFile(folder + "/dpkg", text + "printf %s \"$is\" > \"$at\"\n"));

        for (const std::string& tool : { apt, folder + "/dpkg" })
        {
            std::filesystem::permissions(tool, std::filesystem::perms::owner_all);
        }

        return apt;
    }

    void aptUpdates()
    {
#ifdef _WIN32
        UPDRAFT_SKIP("the stand-ins are shell scripts");
#endif

        static const std::string options =
            "-y -q -o DPkg::Lock::Timeout=0 -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold ";
        SwapState state;

        UPDRAFT_COMPARE(packages("good", 0, true, &state, "deb"), std::string("2"));
        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("committed"));
        UPDRAFT_COMPARE(calls, "apt-get self=1 " + options + "install new.deb\n");

        UPDRAFT_COMPARE(packages("unhealthy", 0, false, &state, "deb"), std::string("1"));
        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("rolledBack"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(calls, "--allow-downgrades --reinstall install previous.deb"),
                        calls);

        UPDRAFT_COMPARE(packages("cut", 9, true, &state, "deb"), std::string("1"));
        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("rolledBack"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(state.error, "apt-get ended with 100"), state.error);
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(state.error, "incomplete"), state.error);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(calls, "dpkg self=1 --force-downgrade"), calls);

        UPDRAFT_COMPARE(packages("changed", 0, true, &state, "deb"), std::string("1"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(state.error, "not the approved one"), state.error);
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(calls, "new.deb"), calls);
    }

    // An update by Windows Installer: 1 is installed, the package of 2 ends with `code`.
    std::string packages(const std::string& name, int code, bool healthy, SwapState* state,
                         const std::string& format = "msi")
    {
        const std::string folder = root + "/" + format + "-" + name;
        const std::string target = folder + "/version";
        const SwapDir dir(folder + "/state/swap");

        REQUIRE(::updraft::test::Dir().mkpath(dir.path));
        REQUIRE(writeFile(target, "1"));
        REQUIRE(writeFile(dir.previousPackage(format), target + "\n1\n0\n"));

        const std::string text = target + "\n2\n" + std::to_string(code) + "\n";

        REQUIRE(writeFile(folder + "/package.upkg", text));

        SwapPlan plan;
        plan.product = "updraft";
        plan.package = folder + "/package.upkg";
        plan.to = "2.0.0";
        plan.format = format;
        plan.installer = format == "deb" ? aptStandIn(folder) : std::string(MSI_STAND_IN);
        plan.busyMs = 300;
        plan.sha256 = name == "changed" ? std::string(64, 'a') : ::updraft::base::Crypto::sha256Hex(text);
        plan.confirmTimeoutMs = 500;
        plan.stopCommand = { CMAKE_COMMAND_PATH, "-E", "true" };
        plan.restartCommand = { CMAKE_COMMAND_PATH, "-E", healthy ? "touch" : "true", dir.confirmed() };
        std::string why;

        REQUIRE_MESSAGE(dir.writePlan(plan, &why), why);

        *state = SwapRunner(dir.path).run();

        calls = readAll(target + ".calls");
        return readAll(target);
    }

    std::string calls;

    void windowsInstallerUpdates()
    {
        SwapState state;

        UPDRAFT_COMPARE(packages("good", 0, true, &state), std::string("2"));
        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("committed"));
        UPDRAFT_COMPARE(
            calls, std::string("/i new.msi /qn /norestart /l*v update-msi.log MSIRESTARTMANAGERCONTROL=Disable\n"));
#ifdef _WIN32 // an exit code elsewhere ends at 255
        UPDRAFT_COMPARE(packages("restart", 3010, true, &state), std::string("2"));
        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("committed"));
        UPDRAFT_COMPARE(state.warnings.size(), std::size_t(1));
#endif
    }

    void windowsInstallerGoesBack()
    {
        SwapState state;

        UPDRAFT_COMPARE(packages("unhealthy", 0, false, &state), std::string("1"));
        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("rolledBack"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(calls, "/i previous.msi"), calls);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(calls, "GOBACK=1 REINSTALLMODE=amus"), calls);
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(state.error, "incomplete"), state.error);

        const std::pair<const char*, const char*> bad[] =
        {
            {
                "failed",
                "ended with 9"
            },
#ifdef _WIN32
                                                                        {
                                                                            "busy",
                                                                            "another installation"
                                                                        },
#endif
                                                                        {
                                                                            "changed",
                                                                            "not the approved one"
                                                                        }
        };

        for (const auto& [name, says] : bad)
        {
            const int code = std::string(name) == "busy" ? 1618 : 9;

            UPDRAFT_COMPARE(packages(name, code, true, &state), std::string("1"));
            UPDRAFT_COMPARE(Phases::name(state.phase), std::string("rolledBack"));
            REQUIRE_MESSAGE(::updraft::base::Text::contains(state.error, says), state.error);
        }

        REQUIRE_MESSAGE(!::updraft::base::Text::contains(calls, "new.msi"), calls); // the changed one never ran
    }

    void agentThatDoesNotExitChangesNothing()
    {
        const World currentWorld = world("stuck", v2, true);
        ::updraft::test::Process sleeper;

        sleeper.start(CMAKE_COMMAND_PATH, { "-E", "sleep", "10" });
        REQUIRE(sleeper.waitForStarted());

        SwapPlan plan = *SwapDir(currentWorld.swap).readPlan(nullptr);
        plan.agentPid = std::int64_t(sleeper.processId());
        plan.waitExitMs = 300;

        REQUIRE(SwapDir(currentWorld.swap).writePlan(plan, nullptr));

        const SwapState state = SwapRunner(currentWorld.swap).run();

        sleeper.kill();
        sleeper.waitForFinished();
        UPDRAFT_COMPARE(Phases::name(state.phase), std::string("failed"));
        UPDRAFT_COMPARE(snapshot(currentWorld.sys), m_old);
    }

    void crashAtEveryPhaseResumesToOldOrNew()
    {
        struct Case
        {
            std::string name;
            bool healthy;
            std::optional<Phase> die;
            int crashAtOp;
            bool expectNew;
        };

        std::vector<Case> cases =
        {
            {
                "die-waiting",
                true,
                Phase::Waiting,
                -1,
                true
            },
            {
                "die-installing",
                true,
                Phase::Installing,
                -1,
                false
            }, // recorded, install not started: resume rolls back (nothing to undo)
            {
                "die-starting",
                true,
                Phase::Starting,
                -1,
                true
            }, // installed, not yet confirmed: resume restarts and waits again
            {
                "die-rollingback",
                false,
                Phase::RollingBack,
                -1,
                false
            },
        };

        for (int op = 0; op < 12; ++op)
        {
            ::updraft::test::ListOps::append(
                cases,
                {
                    Case
                    {
                        ::updraft::base::Text::qtArg(std::string("crash-op-%1"), std::to_string(op)),
                        true,
                        std::nullopt,
                        op,
                        false
                    }
                });
        }

        int crashedInside = 0;

        for (const Case& c : cases)
        {
            const World currentWorld = world(c.name, v2, c.healthy);
            SwapRunner first(currentWorld.swap);
            SwapFaults faults;
            faults.dieAfterRecording = c.die;
            faults.installCrashAtOp = c.crashAtOp;

            first.setFaults(faults);

            const SwapState s1 = first.run();
            if (c.crashAtOp >= 0)
            {
                if (s1.phase != Phase::Installing)
                {
                    continue; // the install has fewer ops than that: nothing crashed
                }

                ++crashedInside;
            }
            else
            {
                UPDRAFT_COMPARE(s1.phase, *c.die);
            }

            const SwapState s2 =
                SwapRunner(currentWorld.swap).run(); // the helper started again (by the agent, or by hand)

            REQUIRE_MESSAGE(Phases::isTerminal(s2.phase), (c.name).c_str());

            const auto tree = snapshot(currentWorld.sys);
            if (c.expectNew)
            {
                REQUIRE_MESSAGE(tree == m_new, (c.name + ": expected the new version").c_str());
                UPDRAFT_COMPARE(s2.phase, Phase::Committed);
            }
            else
            {
                REQUIRE_MESSAGE(
                    tree == m_old,
                    (c.name + ": expected the old version, got " + Phases::name(s2.phase) + " " + s2.error).c_str());
                UPDRAFT_COMPARE(s2.phase, Phase::RolledBack);
            }

            checkClean(currentWorld);
        }

        REQUIRE_MESSAGE(crashedInside >= 4, "the install crash sweep did not hit enough ops");
    }

    void helperBinaryResumesFromTheDirectory()
    {
        const World currentWorld = world("binary", v2, true);
        ::updraft::test::Process p;

        p.start(UPDRAFT_SWAP_EXE, { "--dir", currentWorld.swap });
        REQUIRE(p.waitForFinished(60000));
        REQUIRE_MESSAGE(p.exitCode() == 0, p.readAllStandardError().c_str());
        UPDRAFT_COMPARE(snapshot(currentWorld.sys), m_new);
        UPDRAFT_COMPARE(::updraft::test::Process::execute(UPDRAFT_SWAP_EXE, {}), 2); // usage
    }

    void fileJournalSurvivesATornLine()
    {
        const std::string path = root + "/torn.jsonl";
        FileJournalSink sink(path);

        REQUIRE(sink.append({ 0, 1, "File", "[]", "[]", "pending" }));
        REQUIRE(sink.setStatus(1, "done"));
        REQUIRE(sink.append({ 0, 2, "File", "[]", "[]", "pending" }));

        ::updraft::test::File f(path);

        REQUIRE(f.open(::updraft::test::File::Append));
        f.write("{\"t\":\"s\",\"seq\":2,\"sta"); // crash mid-write
        f.close();

        const auto loadedSink = sink.load();

        UPDRAFT_COMPARE(loadedSink.size(), std::size_t(2));
        UPDRAFT_COMPARE(loadedSink[0].status, std::string("done"));
        UPDRAFT_COMPARE(loadedSink[1].status, std::string("pending"));
        REQUIRE(sink.clear());
        REQUIRE(sink.load().empty());
    }

    // What earlier versions wrote is read, whole or odd, and what is written has the same bytes as ever.
    void theRecordOfAnInstallKeepsItsForm()
    {
        const InstallLog log =
        {
            {
                "file",
                "/opt/a b/\u00e9",
                "",
                "core"
            },
            {
                "mime",
                "C:\\Prog\\x",
                "{\"mime\":\"text/x\"}\n\t\x7f",
                ""
            }
        };

        const std::string text =
            "[{\"kind\":\"file\",\"meta\":\"\",\"section\":\"core\",\"target\":\"/opt/a b/\u00e9\"},"
            "{\"kind\":\"mime\",\"meta\":\"{\\\"mime\\\":\\\"text/x\\\"}\\n\\t\x7f\","
            "\"target\":\"C:\\\\Prog\\\\x\"}]";

        UPDRAFT_COMPARE(InstallLogEntry::toJson(log).dump(), text);

        const auto odd = base::Json::parse(text.substr(0, text.size() - 1) + ",7,{\"kind\":3,\"target\":[]}]");

        REQUIRE(odd);

        const InstallLog back = InstallLogEntry::fromJsonArray(*odd);

        UPDRAFT_COMPARE(back.size(), std::size_t(4));
        UPDRAFT_COMPARE(back[0].section, std::string("core"));
        UPDRAFT_COMPARE(back[1].target, log[1].target);
        UPDRAFT_COMPARE(back[1].meta, log[1].meta);
        REQUIRE((back[2].kind.empty() && back[3].kind.empty() && back[3].target.empty()));
    }

    void aJournalFromBeforeIsRead()
    {
        updraft::test::TempDir dir;
        const std::string path = dir.filePath("old.jsonl");

        REQUIRE(updraft::test::writeFile(
            path,
            "{\"args\":\"[\\\"/opt/a b\\\"]\",\"op\":\"File\",\"seq\":1,\"status\":\"pending\",\"t\":\"e\",\"undo\":\"[{\\\"k\\\":\\\"rm\\\"}]\"}\n"
            "{\"seq\":1,\"status\":\"done\",\"t\":\"s\"}\n"
            "\n"
            "{\"args\":\"[]\",\"op\":\"Exec\",\"seq\":2,\"status\":\"irreversible\",\"t\":\"e\",\"undo\":\"[]\"}\n"));

        const auto loaded = FileJournalSink(path).load();

        UPDRAFT_COMPARE(loaded.size(), std::size_t(2));
        UPDRAFT_COMPARE(loaded[0].seq, 1);
        UPDRAFT_COMPARE(loaded[0].op, std::string("File"));
        UPDRAFT_COMPARE(loaded[0].argsJson, std::string("[\"/opt/a b\"]"));
        UPDRAFT_COMPARE(loaded[0].undoJson, std::string("[{\"k\":\"rm\"}]"));
        UPDRAFT_COMPARE(loaded[0].status, std::string("done"));
        UPDRAFT_COMPARE(loaded[1].status, std::string("irreversible"));

        FileJournalSink sink(dir.filePath("new.jsonl"));

        REQUIRE(sink.append({ 0, 3, "D\u00e9lete", "[\"x\"]", "[]", "pending" }));
        UPDRAFT_COMPARE(updraft::base::Fs::readFile(dir.filePath("new.jsonl"), 4096).value_or(""),
                        std::string("{\"args\":\"[\\\"x\\\"]\",\"op\":\"D\u00e9lete\",\"seq\":3,\"status\":\"pending\","
                                    "\"t\":\"e\",\"undo\":\"[]\"}\n"));
    }
};

UPDRAFT_CASE(TstSwap, systemContextRoundTripsEveryField)
UPDRAFT_CASE(TstSwap, healthyUpdateIsCommitted)
UPDRAFT_CASE(TstSwap, recordOfALargerSetupStays)
UPDRAFT_CASE(TstSwap, unconfirmedUpdateIsRolledBack)
UPDRAFT_CASE(TstSwap, failingInstallIsRolledBack)
UPDRAFT_CASE(TstSwap, packageReplacedAfterPlanningIsRefused)
#ifndef _WIN32
UPDRAFT_CASE(TstSwap, untrustedSwapDirectoryIsNotFollowed)
#endif
UPDRAFT_CASE(TstSwap, windowsInstallerUpdates)
UPDRAFT_CASE(TstSwap, windowsInstallerGoesBack)
UPDRAFT_CASE(TstSwap, aptUpdates)
UPDRAFT_CASE(TstSwap, agentThatDoesNotExitChangesNothing)
UPDRAFT_CASE(TstSwap, crashAtEveryPhaseResumesToOldOrNew)
UPDRAFT_CASE(TstSwap, helperBinaryResumesFromTheDirectory)
UPDRAFT_CASE(TstSwap, fileJournalSurvivesATornLine)
UPDRAFT_CASE(TstSwap, theRecordOfAnInstallKeepsItsForm)
UPDRAFT_CASE(TstSwap, aJournalFromBeforeIsRead)
