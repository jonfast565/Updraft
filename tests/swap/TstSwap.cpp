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
        const std::string p = it.next();
        std::string text = readAll(p);

        if (const std::string log = p.ends_with("/.updraft/state.json")
                                        ? readAll(p.substr(0, p.rfind('/')) + "/install-log.json")
                                        : std::string();
            !log.empty())
        {
            text = ::updraft::base::Text::replaceAll(text, ::updraft::base::Crypto::sha256Hex(log), "<THE LOG'S HASH>");
        }

        m.insert_or_assign(::updraft::test::TextOps::mid(p, dir.size()),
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
        const auto r = uds::compileSource("agent.uds", src, co);

        if (!r.ok())
        {
            ::updraft::test::Log::warning()
                << (r.diagnostics.empty() ? std::string() : r.diagnostics.front().toString());
            return {};
        }

        const std::string out = root + "/agent-" + version + tag + ".upkg";

        if (!pkg::Package::build(out, { 1, "agent", version, std::string(hostTarget()) }, r.program->dump(), {},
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
    World world(const std::string& name, const std::string& pkg, bool healthy)
    {
        World w;
        w.sys = root + "/" + name + "/sys";
        w.ctx = uds::SystemContext::sandbox(w.sys);
        w.inst = w.ctx.home + "/agent";
        w.swap = root + "/" + name + "/state/swap";
        setup::SetupOptions so;
        so.package = v1;
        so.instDir = w.inst;
        so.silent = true;
        so.systemOverride = w.ctx;

        setup::SetupSession s(so);
        std::string err;
        if (!s.load(&err) || !s.install(nullptr).ok)
        {
            ::updraft::test::Log::fatal("cannot install v1: %s", err.c_str());
        }

        ::updraft::test::Dir().mkpath(w.swap);
        SwapPlan p;
        p.product = "agent";
        p.package = pkg;
        p.instDir = w.inst;
        p.from = "1.0.0";
        p.to = "2.0.0";
        p.mode = "upgrade";
        p.system = w.ctx;
        p.confirmTimeoutMs = 1500;
        p.waitExitMs = 2000;
        p.restartCommand =
            healthy ? std::vector<std::string>{ CMAKE_COMMAND_PATH, "-E", "touch", SwapDir(w.swap).confirmed() }
                    : std::vector<std::string>{ CMAKE_COMMAND_PATH, "-E", "true" };
        p.stopCommand = { CMAKE_COMMAND_PATH, "-E", "true" };

        if (std::string planErr; !SwapDir(w.swap).writePlan(p, &planErr))
        {
            ::updraft::test::Log::fatal("plan: %s", planErr.c_str());
        }

        return w;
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
        uds::SystemContext c;
        int n = 0;

        for (const auto& f : uds::SystemContext::fields())
        {
            c.*f.member = "/f" + std::to_string(++n) + "/\u00e9";
        }

        UPDRAFT_COMPARE(n, 13); // fields() lists every member (SystemContext.cpp asserts it)
        REQUIRE(SwapPlan::systemFromJson(SwapPlan::systemToJson(c)) == c);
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
        const World a = world("ref-old", v1, true);
        m_old = snapshot(a.sys);
        setup::SetupOptions so;
        so.package = v2;
        so.instDir = a.inst;
        so.silent = true;
        so.systemOverride = a.ctx;
        setup::SetupSession s(so);
        s.setMode("upgrade", "1.0.0");
        std::string err;
        REQUIRE(s.load(&err));
        const auto r2 = s.install(nullptr);
        REQUIRE_MESSAGE(r2.ok, (r2.error).c_str());
        m_new = snapshot(a.sys);
        REQUIRE(m_old != m_new);
        REQUIRE(::updraft::test::MapOps::value(m_new, "/home/agent/bin/app.txt") == "two");
    }

    void healthyUpdateIsCommitted()
    {
        const World w = world("healthy", v2, true);
        const SwapState s = SwapRunner(w.swap).run();
        UPDRAFT_COMPARE(Phases::name(s.phase), std::string("committed"));
        UPDRAFT_COMPARE(snapshot(w.sys), m_new);
        REQUIRE(!s.installLog.empty());
        UPDRAFT_COMPARE(SwapDir(w.swap).readState()->phase, Phase::Committed);
        checkClean(w);
    }

    void unconfirmedUpdateIsRolledBack()
    {
        const World w = world("unhealthy", v2, false);
        const SwapState s = SwapRunner(w.swap).run();
        UPDRAFT_COMPARE(Phases::name(s.phase), std::string("rolledBack"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(s.error, "did not confirm"), (s.error).c_str());
        UPDRAFT_COMPARE(snapshot(w.sys), m_old);
        REQUIRE(s.installLog.empty());
        checkClean(w);
    }

    void failingInstallIsRolledBack()
    {
        const World w = world("broken", broken, true);
        const SwapState s = SwapRunner(w.swap).run();
        UPDRAFT_COMPARE(Phases::name(s.phase), std::string("rolledBack"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(s.error, "broken build"), (s.error).c_str());
        UPDRAFT_COMPARE(snapshot(w.sys), m_old);
        checkClean(w);
    }

    void packageReplacedAfterPlanningIsRefused()
    {
        const std::string pkg = root + "/swapped.upkg";
        ::updraft::test::File::remove(pkg);
        REQUIRE(::updraft::test::File::copy(v2, pkg));
        const World w = world("swapped", pkg, true);
        SwapPlan p = *SwapDir(w.swap).readPlan(nullptr);
        ::updraft::test::File f(v2);
        REQUIRE(f.open(::updraft::test::File::ReadOnly));
        p.sha256 =
            ::updraft::base::Crypto::toHex(::updraft::base::Crypto::sha256(f.readAll())); // what the manifest signed
        REQUIRE(SwapDir(w.swap).writePlan(p, nullptr));
        ::updraft::test::File::remove(pkg);
        REQUIRE(::updraft::test::File::copy(broken, pkg)); // replaced after the agent checked it
        const SwapState s = SwapRunner(w.swap).run();
        UPDRAFT_COMPARE(Phases::name(s.phase), std::string("rolledBack"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(s.error, "SHA-256"), (s.error).c_str());
        UPDRAFT_COMPARE(snapshot(w.sys), m_old);
    }

#ifndef _WIN32
    void untrustedSwapDirectoryIsNotFollowed()
    {
        const World w = world("open", v2, true);
        ::updraft::test::File::setPermissions(
            w.swap, ::updraft::test::File::Permissions(0x7777)); // anyone could have written the plan
        const SwapState s = SwapRunner(w.swap).run();
        UPDRAFT_COMPARE(Phases::name(s.phase), std::string("failed"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(s.error, "untrusted"), (s.error).c_str());
        UPDRAFT_COMPARE(snapshot(w.sys), m_old);
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(SwapDir(w.swap).state()),
                        "nothing may be written into an untrusted directory");
        REQUIRE(
            !::updraft::test::FileInfo::exists(SwapDir(w.swap).confirmed())); // and no command from the plan was run
    }
#endif

    void agentThatDoesNotExitChangesNothing()
    {
        const World w = world("stuck", v2, true);
        ::updraft::test::Process sleeper;
        sleeper.start(CMAKE_COMMAND_PATH, { "-E", "sleep", "10" });
        REQUIRE(sleeper.waitForStarted());
        SwapPlan p = *SwapDir(w.swap).readPlan(nullptr);
        p.agentPid = std::int64_t(sleeper.processId());
        p.waitExitMs = 300;
        REQUIRE(SwapDir(w.swap).writePlan(p, nullptr));
        const SwapState s = SwapRunner(w.swap).run();
        sleeper.kill();
        sleeper.waitForFinished();
        UPDRAFT_COMPARE(Phases::name(s.phase), std::string("failed"));
        UPDRAFT_COMPARE(snapshot(w.sys), m_old);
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
            const World w = world(c.name, v2, c.healthy);
            SwapRunner first(w.swap);
            SwapFaults f;
            f.dieAfterRecording = c.die;
            f.installCrashAtOp = c.crashAtOp;
            first.setFaults(f);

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

            const SwapState s2 = SwapRunner(w.swap).run(); // the helper started again (by the agent, or by hand)
            REQUIRE_MESSAGE(Phases::isTerminal(s2.phase), (c.name).c_str());

            const auto tree = snapshot(w.sys);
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

            checkClean(w);
        }

        REQUIRE_MESSAGE(crashedInside >= 4, "the install crash sweep did not hit enough ops");
    }

    void helperBinaryResumesFromTheDirectory()
    {
        const World w = world("binary", v2, true);
        ::updraft::test::Process p;
        p.start(UPDRAFT_SWAP_EXE, { "--dir", w.swap });
        REQUIRE(p.waitForFinished(60000));
        REQUIRE_MESSAGE(p.exitCode() == 0, p.readAllStandardError().c_str());
        UPDRAFT_COMPARE(snapshot(w.sys), m_new);
        UPDRAFT_COMPARE(::updraft::test::Process::execute(UPDRAFT_SWAP_EXE, {}), 2); // usage
    }

    void fileJournalSurvivesATornLine()
    {
        const std::string path = root + "/torn.jsonl";
        FileJournalSink s(path);
        REQUIRE(s.append({ 0, 1, "File", "[]", "[]", "pending" }));
        REQUIRE(s.setStatus(1, "done"));
        REQUIRE(s.append({ 0, 2, "File", "[]", "[]", "pending" }));
        ::updraft::test::File f(path);
        REQUIRE(f.open(::updraft::test::File::Append));
        f.write("{\"t\":\"s\",\"seq\":2,\"sta"); // crash mid-write
        f.close();
        const auto e = s.load();
        UPDRAFT_COMPARE(e.size(), std::size_t(2));
        UPDRAFT_COMPARE(e[0].status, std::string("done"));
        UPDRAFT_COMPARE(e[1].status, std::string("pending"));
        REQUIRE(s.clear());
        REQUIRE(s.load().empty());
    }
};

UPDRAFT_CASE(TstSwap, systemContextRoundTripsEveryField)
UPDRAFT_CASE(TstSwap, healthyUpdateIsCommitted)
UPDRAFT_CASE(TstSwap, unconfirmedUpdateIsRolledBack)
UPDRAFT_CASE(TstSwap, failingInstallIsRolledBack)
UPDRAFT_CASE(TstSwap, packageReplacedAfterPlanningIsRefused)
#ifndef _WIN32
UPDRAFT_CASE(TstSwap, untrustedSwapDirectoryIsNotFollowed)
#endif
UPDRAFT_CASE(TstSwap, agentThatDoesNotExitChangesNothing)
UPDRAFT_CASE(TstSwap, crashAtEveryPhaseResumesToOldOrNew)
UPDRAFT_CASE(TstSwap, helperBinaryResumesFromTheDirectory)
UPDRAFT_CASE(TstSwap, fileJournalSurvivesATornLine)
