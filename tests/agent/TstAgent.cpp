// M4 exit criteria: publish v1 -> v2 on a fake GitHub, the agent upgrades; recall in the policy -> it downgrades to
// v1 from its package cache; plus the failure modes that matter (bad signatures, replayed policy, corrupt
// packages, failing health checks, crashes mid-install) and the IPC surface.
#include "AgentFixture.h"
#include "EventSpy.h"
#include "Fixture.h"
#include "support/Date.h"
#include "support/DateTime.h"
#include "support/Dir.h"
#include "support/FakeGitHub.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/IpcSession.h"
#include "support/JsonOps.h"
#include "support/ListOps.h"
#include "support/LocalSocket.h"
#include "support/Log.h"
#include "support/Random.h"
#include "support/RootText.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "support/Time.h"
#include "support/Wait.h"
#include "TestEngine.h"
#include "TestService.h"
#include "UndoSetup.h"
#include "updraft/agent/AgentService.h"
#include "updraft/agent/Removal.h"
#include "updraft/agent/ServiceSpec.h"
#include "updraft/agent/ServiceUnit.h"
#include "updraft/agent/StatePrep.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/base/Xml.h"
#include "updraft/base/XmlElement.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signature.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/StepBack.h"
#include "updraft/package/BuildOptions.h"
#include "updraft/package/Delta.h"
#include "updraft/package/Package.h"
#include "updraft/package/PackageContents.h"
#include "updraft/package/PackageEntry.h"
#include "updraft/package/PackageInfo.h"
#include "updraft/package/PackageLimits.h"
#include "updraft/package/PackageListing.h"
#include "updraft/swap/Phase.h"
#include "updraft/swap/Phases.h"
#include "updraft/swap/SwapDir.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/StateJournalSink.h"
#include "updraft/uds/Target.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <vector>
#ifndef _WIN32
#include <csignal>
#endif
#ifdef _WIN32
#include <windows.h>
#endif

namespace
{

// The value a launchd plist gives `key` in its top dict: "<element text", e.g. "<true" or "<integer 18".
std::string plistValue(const std::string& plist, const std::string& key)
{
    updraft::base::XmlElement root;

    std::string error;
    if (!updraft::base::Xml::read(plist, &root, &error) || root.children.empty())
    {
        return "error " + error;
    }

    const auto& dict = root.children[0].children;
    for (std::size_t i = 0; i + 1 < dict.size(); ++i)
    {
        if (dict[i].name == "key" && dict[i].text == key)
        {
            return "<" + dict[i + 1].name + (dict[i + 1].text.empty() ? "" : " " + dict[i + 1].text);
        }
    }

    return {};
}

std::string cfgNoKey()
{
    return R"({"policy_repo":"a/b"})";
}

std::string cfgInsecureApi()
{
    return R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","github_api":"http://evil.example"})";
}

std::string cfgGood()
{
    return R"({"scope":"user","policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
           R"(","products":[{"name":"p","repo":"o/r","health_check":["x","y"]}]})";
}

std::string cfgBadProduct()
{
    return R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","products":[{"name":"p"}]})";
}

std::string kRaw0()
{
    return R"({"start":"02:00","end":"05:00"})";
}

std::string kRaw1()
{
    return R"({"start":"22:00","end":"04:00","days":["sat"]})";
}

std::string kRaw2()
{
    return R"({"start":"25:00","end":"x"})";
}

std::string kRaw3()
{
    return R"({"start":"01:00","end":"02:00","days":["funday"]})";
}

std::string kRaw4()
{
    return R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
           R"(","proxy":"http://p:1","max_bytes_per_sec":524288,"defer_on_metered":false,"maintenance_window":{"start":"01:00","end":"02:00"}})";
}

std::string kRaw5()
{
    return R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","proxy":"gopher://p"})";
}

void undoSetup(UndoSetup& u, bool noUndoOn2, int windowHours = 72)
{
    UVERIFY(u.f.init());
    std::string why;
    u.f.publish("0.9.0", u.f.makePackage("0.9.0", { { "app.txt", "zero" } }, &why));
    u.f.publish("1.0.0", u.f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
    u.f.noUndo = noUndoOn2;
    u.f.publish("2.0.0", u.f.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
    u.f.noUndo = false;
    u.f.setPolicy(1, "1.0.0");
    AgentConfig cfg = u.f.config();
    cfg.undoWindowHours = windowHours;
    u.a = std::make_unique<TestEngine>(cfg);
    UVERIFY(u.a->start(&u.err));
    UVERIFY(runUntilIdle(*u.a));
    UCOMPARE(u.f.installed(u.a->db()), std::string("1.0.0"));
    UVERIFY(u.a->install("acme-app", "2.0.0", &u.err)); // the update to undo
    UTRY(!u.a->busy(), 30000);
    UCOMPARE(u.f.installed(u.a->db()), std::string("2.0.0"));
    u.ok = true;
}

std::string lastFailure(AgentEngine& a)
{
    const auto failed = a.db().jobsInState("failed");
    return failed.empty() ? std::string() : failed.back().error;
}

#undef UVERIFY
#undef UCOMPARE
#undef UTRY

}

class TstAgent
{
public:
    // From the start only errors are written down, and what was done to the machine; the owner may ask for more.
    void onlyWhatMattersIsWrittenDown()
    {
        const auto said = [](const std::string& level)
        {
            Fixture f;
            REQUIRE(f.init());
            std::string why;
            std::string all;
            f.publish("1.0.0", f.makePackage("1.0.0", { { "a", "1" } }, &why));
            f.setPolicy(1, "1.0.0");
            AgentConfig c = f.config();
            c.log.level = level;
            TestEngine e(c);
            REQUIRE(e.start(&why));
            REQUIRE(runUntilIdle(e));
            e.record("warn", {}, "command 7: refused");
            e.log("warn", {}, "a small thing");
            e.log("error", {}, "a bad thing");

            for (const base::Json& h : e.history(100))
            {
                all += h["message"].asString() + '\n';
            }

            return all;
        };

        const std::string from = AgentConfig{}.log.level;
        const std::string few = said(from);
        const std::string more = said("warning");
        UPDRAFT_COMPARE(from, std::string("error"));
        const auto has = [](const std::string& all, const char* what)
        {
            return base::Text::contains(all, what);
        };

        REQUIRE_MESSAGE(
            (has(few, "1.0.0") && has(few, "command 7") && has(few, "a bad thing") && !has(few, "a small thing")), few);
        REQUIRE((has(more, "command 7") && has(more, "a small thing")));
        REQUIRE((!AgentConfig::Log::valid("warn") && !AgentConfig::Log::valid("") &&
                 AgentConfig::Log{ "info" }.keeps("info")));
    }

    void installsInARowAreCounted()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;

        for (const std::string version : { "1.0.0", "2.0.0" })
        {
            const auto package = f.makePackage(version, { { "app.txt", version } }, &why);
            REQUIRE_MESSAGE(!package.pkg.empty(), why.c_str());
            f.publish(version, package);
        }

        TestEngine e(f.config());
        REQUIRE_MESSAGE(e.start(&why), why.c_str());
        EventSpy events(e);
        const auto counted = [&]
        {
            std::set<std::pair<std::int64_t, std::int64_t>> all;

            for (const auto& event : events)
            {
                if (event.name == "jobProgress")
                {
                    all.insert(
                        { event.params["number"].integer().value_or(0), event.params["of"].integer().value_or(0) });
                }
            }

            events.clear();
            return all;
        };

        f.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(counted().size(), 1); // a single one is not counted
        REQUIRE_MESSAGE(e.install("acme-app", "2.0.0", &why), why.c_str());
        REQUIRE_MESSAGE(e.install("acme-app", "1.0.0", &why), why.c_str());
        REQUIRE(runUntilIdle(e));
        const auto two = counted();
        REQUIRE((two.contains({ 1, 2 }) && two.contains({ 2, 2 })));

        for (const auto& [number, of] : two)
        {
            REQUIRE_MESSAGE((of == 2 || (of == 0 && number == 0)), number);
        }

        REQUIRE_MESSAGE(e.install("acme-app", "2.0.0", &why), why.c_str());
        REQUIRE(runUntilIdle(e));
        REQUIRE((counted() == std::set<std::pair<std::int64_t, std::int64_t>>{ { 0, 0 } })); // the count starts again
    }

    void upgradeThenRecallDowngradesFromCache()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", { { "app.txt", "one" }, { "old-only.txt", "gone in v2" } }, &why);
        REQUIRE_MESSAGE(!v1.pkg.empty(), (why).c_str());
        const auto v2 = f.makePackage("2.0.0", { { "app.txt", "two" }, { "new.txt", "added in v2" } }, &why);
        REQUIRE_MESSAGE(!v2.pkg.empty(), (why).c_str());
        f.publish("1.0.0", v1);
        f.publish("2.0.0", v2);

        TestEngine e(f.config());
        std::string err;
        REQUIRE_MESSAGE(e.start(&err), err.c_str());
        EventSpy finished(e);

        f.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));

        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(e.db().product("acme-app")->previousVersion, std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("two"));
        REQUIRE(::updraft::test::FileInfo::exists(f.instDir() + "/bin/new.txt"));
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(f.instDir() + "/bin/old-only.txt"),
                        "a file the new version no longer ships must be removed");
        REQUIRE(::updraft::test::FileInfo::exists(f.state + "/cache/acme-app-1.0.0-" + Fixture::host() + ".upkg"));

        // progress events were emitted for download and install phases
        std::vector<std::string> phases;

        for (const auto& args : finished)
        {
            if (args.name == "jobProgress")
            {
                ::updraft::test::ListOps::append(phases, { args.params["phase"].asString() });
            }
        }

        REQUIRE(((std::ranges::find(phases, "download") != phases.end()) &&
                 (std::ranges::find(phases, "install") != phases.end())));

        // recall: stable moves back to 1.0.0 and 2.0.0 is recalled

        const std::string v1Dl = "/dl/" + std::to_string(f.pkgAssetId["1.0.0"]);
        const int dlBefore = f.gh.requestsMatching(v1Dl).size();
        f.setPolicy(3, "1.0.0", {}, { "2.0.0" });
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));
        REQUIRE(::updraft::test::FileInfo::exists(f.instDir() + "/bin/old-only.txt"));
        REQUIRE(!::updraft::test::FileInfo::exists(f.instDir() + "/bin/new.txt"));
        UPDRAFT_COMPARE(f.gh.requestsMatching(v1Dl).size(),
                        dlBefore); // v1 package restored from the local cache: not downloaded again
        UPDRAFT_COMPARE(e.db().jobsInState("running").size(), 0);

        f.setPolicy(2, "2.0.0"); // a validly signed but older policy (replay)
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(e.status()["lastCheckError"].asString(), "older"),
                        (e.status()["lastCheckError"].asString()).c_str());
    }

    // Somebody has the fleet server and its key: what is on the machine stays, whichever way it is asked to go back.
    void theServersWordTakesNoMachineBack()
    {
        Fixture f;
        REQUIRE(f.init());
        const std::string server = f.fleet.service("server", { Right::kPolicy, Right::kSettings });
        std::string why;

        for (const std::string version : { "0.9.0", "1.0.0", "2.0.0" })
        {
            f.publish(version, f.makePackage(version, { { "app.txt", version } }, &why));
        }

        TestEngine e(f.config());
        REQUIRE_MESSAGE(e.start(&why), why);
        int serial = 0;
        const auto says = [&](const std::string& version, const std::vector<std::string>& recalled = {})
        {
            f.setPolicy(++serial, version, {}, recalled, server);
            REQUIRE(runUntilIdle(e));
            REQUIRE_MESSAGE(e.status()["lastCheckError"].asString().empty(), e.status()["lastCheckError"].asString());
            return f.installed(e.db());
        };

        const auto word = [&](const std::string& key, const std::string& from, const std::string& to)
        {
            const auto now = std::chrono::floor<std::chrono::seconds>(base::Time::now());
            const auto s = StepBack::sign({ "acme-app", from, to, now, now + std::chrono::hours(48) }, key, &why);
            REQUIRE_MESSAGE(s, why);
            f.topExtra = R"("step_backs":)" +
                         base::Json(base::Json::Array
                         {
                             base::Json().set("document", s->document).set("signatures", s->signatures)
                         })
                             .dump() +
                         ",";
        };

        UPDRAFT_COMPARE(says("1.0.0"), std::string("1.0.0"));
        UPDRAFT_COMPARE(says("2.0.0"), std::string("2.0.0"));              // forward it may
        UPDRAFT_COMPARE(says("1.0.0"), std::string("2.0.0"));              // a lowered channel
        UPDRAFT_COMPARE(says("1.0.0", { "2.0.0" }), std::string("2.0.0")); // a recall
        f.productExtra = R"("pins":{"machine:machine-1":"1.0.0"})";
        UPDRAFT_COMPARE(says("2.0.0"), std::string("2.0.0")); // a pin
        f.productExtra = R"("platform_overrides":{")" + Fixture::host() + R"(":{"stable":"1.0.0"}})";
        UPDRAFT_COMPARE(says("2.0.0"), std::string("2.0.0"));
        f.productExtra.clear();
        const base::Json status = e.products(); // and the window says why
        REQUIRE_MESSAGE(base::Text::contains(status.dump(), "needsPerson"), status.dump());
        word(server, "2.0.0", "1.0.0");
        UPDRAFT_COMPARE(says("1.0.0"), std::string("2.0.0")); // its own word for it
        word(f.keys.secretKey, "2.0.0", "0.9.0");
        UPDRAFT_COMPARE(says("1.0.0"), std::string("2.0.0")); // a person's, for another version
        word(f.keys.secretKey, "2.0.0", "1.0.0");
        UPDRAFT_COMPARE(says("1.0.0", { "2.0.0" }), std::string("1.0.0"));

        // Removed, and an older one put there afterwards
        f.topExtra.clear();
        REQUIRE(e.db().removeProduct(e.db().createJob("acme-app", "uninstall", "1.0.0", ""), "acme-app", {}));
        REQUIRE(e.db().setSetting(Removal::hadKey("acme-app"), "1.0.0"));
        UPDRAFT_COMPARE(says("0.9.0"), std::string());
        word(f.keys.secretKey, "1.0.0", "0.9.0");
        UPDRAFT_COMPARE(says("0.9.0"), std::string("0.9.0"));
    }

    // The work list's install job: its number, phase and state.
    static base::Json installWork(AgentEngine& e)
    {
        const base::Json all = e.work();
        for (const base::Json& w : all.array())
        {
            if (w["kind"].asString() == "install" && w.contains("job"))
            {
                return w;
            }
        }

        return {};
    }

    // v1 installed, and v2 published as a package whose install takes a while (ops with pauses between them).
    static bool slowUpgrade(Fixture& f, TestEngine& e)
    {
        std::string why;
        const auto v1 = f.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        f.sectionExtra =
            "  Sleep 250\n  Sleep 250\n  Sleep 250\n  Sleep 250\n  Sleep 250\n  Sleep 250\n  Sleep 250\n  Sleep 250\n";
        const auto v2 = f.makePackage("2.0.0", { { "app.txt", "two" }, { "new.txt", "added in v2" } }, &why);

        if (v1.pkg.empty() || v2.pkg.empty())
        {
            MESSAGE(why.c_str());
            return false;
        }

        f.publish("1.0.0", v1);
        f.publish("2.0.0", v2);
        f.setPolicy(1, "1.0.0");

        if (!runUntilIdle(e) || f.installed(e.db()) != "1.0.0")
        {
            MESSAGE((std::string("v1 not installed: ") + lastFailure(e)).c_str());
            return false;
        }

        std::string err;
        if (!e.install("acme-app", "2.0.0", &err))
        {
            MESSAGE(err.c_str());
            return false;
        }

        const auto done = [&]
        {
            return installWork(e)["phase"].asString() == "install";
        };

        return updraft::test::Wait::waitFor(done, 20000);
    }

    // While 2.0.0 installs, the server's next policy says 1.5.0. That is newer than what the computer had, but not than
    // what it has by then.
    void aQueuedVersionIsAskedAgain()
    {
        Fixture f;
        REQUIRE(f.init());
        const std::string server = f.fleet.service("server", { Right::kPolicy });
        TestEngine e(f.config());
        std::string err;
        REQUIRE_MESSAGE(e.start(&err), err);
        REQUIRE(slowUpgrade(f, e));
        f.sectionExtra.clear();
        f.publish("1.5.0", f.makePackage("1.5.0", { { "app.txt", "between" } }, &err));
        f.setPolicy(2, "1.5.0", {}, {}, server);
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(e.db().currentPolicySerial().value_or(0), std::int64_t(2));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("2.0.0"));
    }

    // Stopped while it installs, the update stops before its next step and everything it changed is rolled back.
    void aStoppedInstallRollsBack()
    {
        Fixture f;
        REQUIRE(f.init());
        TestEngine e(f.config());
        std::string err;
        REQUIRE_MESSAGE(e.start(&err), err.c_str());
        REQUIRE(slowUpgrade(f, e));
        const int job = int(installWork(e)["job"].asInt());
        UPDRAFT_COMPARE(e.controlJob(fleet::JobControl::Op::Resume, job).refusal, std::string("not-paused"));
        const auto a = e.controlJob(fleet::JobControl::Op::Stop, job);
        REQUIRE(a.refusal.empty());
        REQUIRE(a.pending);
        UPDRAFT_TRY(!e.busy(), 20000);
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));
        REQUIRE(!::updraft::test::FileInfo::exists(f.instDir() + "/bin/new.txt"));
        UPDRAFT_COMPARE(e.db().jobsInState("rolledback").size(), std::size_t(1));
        UPDRAFT_COMPARE(e.controlJob(fleet::JobControl::Op::Stop, job).refusal, std::string("no-job"));
    }

    // The tray app's pause has no command to end with: it lasts at most kMaxPauseHours, then the install goes on.
    void aPauseEndsByItselfAtItsTimeLimit()
    {
        Fixture f;
        REQUIRE(f.init());
        std::atomic<int> hoursAhead{ 0 }; // the engine's clock offset; declared first so it outlives the engine
        TestEngine e(f.config());
        const auto clock = [&hoursAhead]
        {
            return base::Time::now() + std::chrono::hours(hoursAhead.load());
        };

        e.setClock(clock);
        e.setPauseCheckEvery(std::chrono::milliseconds(50));
        std::string err;
        REQUIRE_MESSAGE(e.start(&err), err.c_str());
        REQUIRE(slowUpgrade(f, e));
        const int job = int(installWork(e)["job"].asInt());
        UPDRAFT_COMPARE(installWork(e)["can"].dump(), std::string(R"(["stop","pause"])")); // what the tray app offers
        REQUIRE(e.controlJob(fleet::JobControl::Op::Pause, job).pending);
        UPDRAFT_TRY_COMPARE(installWork(e)["state"].asString(), std::string("paused"), 10000);
        UPDRAFT_COMPARE(installWork(e)["can"].dump(), std::string(R"(["stop","resume"])"));
        UPDRAFT_COMPARE(installWork(e)["product"].asString(), std::string("acme-app"));
        hoursAhead = AgentEngine::kMaxPauseHours - 1;
        ::updraft::test::Wait::wait(400);
        UPDRAFT_COMPARE(installWork(e)["state"].asString(), std::string("paused")); // within the limit it holds
        REQUIRE(e.busy());
        hoursAhead = AgentEngine::kMaxPauseHours + 1;
        UPDRAFT_TRY(!e.busy(), 20000);
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("2.0.0"));
        bool said = false;

        for (const base::Json& h : e.history(50))
        {
            said |= base::Text::contains(h["message"].asString(), "reached its time limit");
        }

        REQUIRE(said);
    }

    // Paused, the install holds before its next step (and says so); resumed, it finishes as if never paused.
    void aPausedInstallHoldsBetweenSteps()
    {
        Fixture f;
        REQUIRE(f.init());
        TestEngine e(f.config());
        std::string err;
        REQUIRE_MESSAGE(e.start(&err), err.c_str());
        EventSpy events(e);
        REQUIRE(slowUpgrade(f, e));
        const int job = int(installWork(e)["job"].asInt());
        REQUIRE(e.controlJob(fleet::JobControl::Op::Pause, job).pending);
        UPDRAFT_COMPARE(e.controlJob(fleet::JobControl::Op::Pause, job).refusal, std::string("already-paused"));
        UPDRAFT_TRY(installWork(e)["state"].asString() == "paused", 10000);
        REQUIRE(events.contains("jobPaused"));
        UPDRAFT_COMPARE(e.db().jobsInState("paused").size(), std::size_t(1));
        const auto done = []
        {
            return false;
        };

        updraft::test::Wait::waitFor(done,
                                     2500); // longer than the rest of the install
        REQUIRE(e.busy());
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        REQUIRE(e.controlJob(fleet::JobControl::Op::Resume, job).refusal.empty());
        UPDRAFT_TRY(!e.busy(), 20000);
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("two"));
        UPDRAFT_COMPARE(e.controlJob(fleet::JobControl::Op::Pause, 999).refusal, std::string("no-job"));
        UPDRAFT_COMPARE(e.controlWork(fleet::JobControl::Op::Pause, "cmd-nothing").refusal, std::string("no-job"));
    }

    // An engine that goes away while an install holds does not wait for a resume that will never come.
    void aPausedInstallDoesNotHoldUpShutdown()
    {
        Fixture f;
        REQUIRE(f.init());
        auto e = std::make_unique<TestEngine>(f.config());
        std::string err;
        REQUIRE_MESSAGE(e->start(&err), err.c_str());
        REQUIRE(slowUpgrade(f, *e));
        REQUIRE(e->controlJob(fleet::JobControl::Op::Pause, int(installWork(*e)["job"].asInt())).pending);
        UPDRAFT_TRY(installWork(*e)["state"].asString() == "paused", 10000);
        const auto start = std::chrono::steady_clock::now();
        e.reset();
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    }

    void refusesPoliciesApprovedByAnotherKey()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", { { "a", "1" } }, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0", {}, {}, ::updraft::base::Crypto::generateKeyPair().secretKey);
        TestEngine e(f.config());
        std::string err;
        REQUIRE(e.start(&err));
        REQUIRE(runUntilIdle(e));
        REQUIRE(f.installed(e.db()).empty());
        REQUIRE(::updraft::base::Text::contains(e.status()["lastCheckError"].asString(), "refused"));
        REQUIRE(!::updraft::test::FileInfo::exists(f.instDir()));
    }

    void refusesTamperedPackagesAndBadManifests()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", { { "a", "1" } }, &why);
        f.publish("1.0.0", v1, /*tamperSha=*/true);
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        REQUIRE(e.start(&err));
        REQUIRE(runUntilIdle(e));
        REQUIRE_MESSAGE(f.installed(e.db()).empty(),
                        "a package that does not match its signed hash must never be installed");
        REQUIRE(!::updraft::test::FileInfo::exists(f.instDir()));

        // manifest signed by the wrong key
        Fixture g;
        REQUIRE(g.init());
        const auto p = g.makePackage("1.0.0", { { "a", "1" } }, &why);
        g.publish("1.0.0", p, false, ::updraft::base::Crypto::generateKeyPair().secretKey);
        g.setPolicy(1, "1.0.0");
        TestEngine e2(g.config());
        REQUIRE(e2.start(&err));
        REQUIRE(runUntilIdle(e2));
        REQUIRE(g.installed(e2.db()).empty());
        REQUIRE((::updraft::base::Text::contains(e2.history(20)[0]["message"].asString(), "signature") ||
                 ::updraft::base::Text::contains(e2.history(20)[1]["message"].asString(), "signature")));
    }

    void failingHealthCheckRollsBackAutomatically()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        const auto v2 = f.makePackage("2.0.0", { { "app.txt", "two" } }, &why);
        f.publish("1.0.0", v1);
        f.publish("2.0.0", v2);
        std::string err;

        {
            TestEngine a(f.config({ CMAKE_COMMAND_PATH, "-E", "true" }));
            REQUIRE(a.start(&err));
            f.setPolicy(1, "1.0.0");
            REQUIRE(runUntilIdle(a));
            UPDRAFT_COMPARE(f.installed(a.db()), std::string("1.0.0"));
        }

        TestEngine b(f.config({ CMAKE_COMMAND_PATH, "-E", "false" }));
        REQUIRE(b.start(&err));
        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(b));
        UPDRAFT_TRY(!b.busy(), 30000);
        UPDRAFT_COMPARE(f.installed(b.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("one"));
        bool sawHealth = false;

        for (const auto& v : b.history(50))
        {
            sawHealth |= ::updraft::base::Text::contains(v["message"].asString(), "health check");
        }

        REQUIRE(sawHealth);
    }

    // A health check that cannot even start is a failed check (rolled back), not a job that waits forever.
    void healthCheckThatCannotStartRollsBack()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        std::string err;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", { { "app.txt", "two" } }, &why));

        {
            TestEngine a(f.config());
            REQUIRE(a.start(&err));
            f.setPolicy(1, "1.0.0");
            REQUIRE(runUntilIdle(a));
        }

        TestEngine b(f.config({ f.root + "/no-such-health-check" }));
        REQUIRE(b.start(&err));
        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(b));
        UPDRAFT_TRY(!b.busy(), 30000);
        UPDRAFT_COMPARE(f.installed(b.db()), std::string("1.0.0"));
        bool sawReason = false;

        for (const auto& v : b.history(50))
        {
            sawReason |=
                ::updraft::base::Text::contains(v["message"].asString(), "health check failed (could not start)");
        }

        REQUIRE(sawReason);
    }

    void deltaUpdateDownloadsOnlyTheDifference()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        std::string err;
        std::string big(300'000, '\0');

        ::updraft::test::Random rng(5);
        for (char& c : big)
        {
            c = char(rng.bounded(256u));
        }

        const auto v1 = f.makePackage("1.0.0", { { "app.txt", "one" }, { "big.bin", big } }, &why);
        const auto v2 = f.makePackage("2.0.0", { { "app.txt", "two" }, { "big.bin", big } }, &why);
        const auto v3 = f.makePackage("3.0.0", { { "app.txt", "three" }, { "big.bin", big } }, &why);
        f.publish("1.0.0", v1);
        REQUIRE(
            pkg::Delta::make(std::string(v1.path), std::string(v2.path), std::string(f.root + "/d12.udelta"), 5).ok());
        REQUIRE(f.publishWithDelta("2.0.0", v2, "1.0.0", f.root + "/d12.udelta"));
        REQUIRE(
            pkg::Delta::make(std::string(v2.path), std::string(v3.path), std::string(f.root + "/d23.udelta"), 5).ok());
        // 3.0.0's delta is served damaged: the hash check must reject it and the agent must fall back to the full
        // package
        REQUIRE(f.publishWithDelta("3.0.0", v3, "2.0.0", f.root + "/d23.udelta",
                                   std::string(readAll(f.root + "/d23.udelta")).replace(30, 4, "ZZZZ")));

        TestEngine a(f.config());
        REQUIRE(a.start(&err));
        f.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(a));
        UPDRAFT_COMPARE(f.installed(a.db()), std::string("1.0.0"));

        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(a));
        UPDRAFT_COMPARE(f.installed(a.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("two"));
        UPDRAFT_COMPARE(f.gh.requestsMatching("/dl/" + std::to_string(f.pkgAssetId["2.0.0"])).size(),
                        0); // full package never fetched
        UPDRAFT_COMPARE(f.gh.requestsMatching("/dl/" + std::to_string(f.deltaAssetId["2.0.0"])).size() > 0, true);
        UPDRAFT_COMPARE(
            ::updraft::base::Crypto::sha256Hex(readAll(f.state + "/cache/acme-app-2.0.0-" + Fixture::host() + ".upkg")),
            v2.sha); // rebuilt byte-for-byte

        f.setPolicy(3, "3.0.0");
        REQUIRE(runUntilIdle(a));
        UPDRAFT_COMPARE(f.installed(a.db()), std::string("3.0.0"));
        UPDRAFT_COMPARE(readAll(f.instDir() + "/bin/app.txt"), std::string("three"));
        REQUIRE(f.gh.requestsMatching("/dl/" + std::to_string(f.pkgAssetId["3.0.0"])).size() >
                0); // fell back to the full package
    }

    void deltaIsSkippedWhenTheBasePackageIsNotCached()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        std::string err;
        std::string big(100'000, '\0');

        ::updraft::test::Random rng(6);
        for (char& c : big)
        {
            c = char(rng.bounded(256u));
        }

        const auto v1 = f.makePackage("1.0.0", { { "app.txt", "one" }, { "big.bin", big } }, &why);
        const auto v2 = f.makePackage("2.0.0", { { "app.txt", "two" }, { "big.bin", big } }, &why);
        f.publish("1.0.0", v1);
        REQUIRE(
            pkg::Delta::make(std::string(v1.path), std::string(v2.path), std::string(f.root + "/d.udelta"), 5).ok());
        REQUIRE(f.publishWithDelta("2.0.0", v2, "1.0.0", f.root + "/d.udelta"));
        TestEngine a(f.config());
        REQUIRE(a.start(&err));
        f.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(a));
        ::updraft::test::Dir(f.state + "/cache")
            .removeRecursively(); // e.g. cleaned by the user: no base to apply the delta to
        ::updraft::test::Dir().mkpath(f.state + "/cache");
        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(a));
        UPDRAFT_COMPARE(f.installed(a.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(f.gh.requestsMatching("/dl/" + std::to_string(f.deltaAssetId["2.0.0"])).size(), 0);
    }

private:
    // 1.0.0 is installed normally; the agent's config then marks the product as the agent itself.
    struct SelfWorld
    {
        Fixture f;
        AgentConfig cfg;
        std::string swapDir;
    };

    static bool selfWorld(SelfWorld& w, int swapTimeoutMs)
    {
        if (!w.f.init())
        {
            return false;
        }

        std::string why;
        std::string err;
        const auto v1 = w.f.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        const auto v2 = w.f.makePackage("2.0.0", { { "app.txt", "two" } }, &why);
        w.f.publish("1.0.0", v1);
        w.f.publish("2.0.0", v2);
        w.cfg = w.f.config();

        {
            TestEngine a(w.cfg);

            if (!a.start(&err))
            {
                return false;
            }

            w.f.setPolicy(1, "1.0.0");

            if (!runUntilIdle(a) || w.f.installed(a.db()) != "1.0.0")
            {
                return false;
            }
        }

        w.cfg.products[0].self = true;
        w.cfg.products[0].selfConfirmMs = 300;
        w.cfg.products[0].selfSwapTimeoutMs = swapTimeoutMs;
        w.cfg.swapHelper = UPDRAFT_SWAP_EXE;
        w.cfg.selfAgentPid = -1; // this test process never exits: do not wait for it
        w.cfg.selfRestartCommand = { CMAKE_COMMAND_PATH, "-E", "true" }; // "the service manager restarts the agent"
        w.cfg.selfStopCommand = { CMAKE_COMMAND_PATH, "-E", "true" };
        w.swapDir = selfswap::SwapDir::forStateDir(w.cfg.stateDir);
        return true;
    }

    static std::string swapPhase(const std::string& dir)
    {
        const auto st = selfswap::SwapDir(dir).readState();

        if (st && st->phase == selfswap::Phase::Failed)
        {
            ::updraft::test::Log::warning() << "swap failed:" << st->error.c_str();
        }

        return st ? selfswap::Phases::name(st->phase) : std::string();
    }

    static void handOff(SelfWorld& w, std::vector<std::string>* restarts)
    {
        std::string err;
        TestEngine a(w.cfg);
        const auto hook = [&](const std::string& p)
        {
            ::updraft::test::ListOps::append(*restarts, { p });
        };

        a.setRestartHook(hook);
        REQUIRE(a.start(&err));
        w.f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(a));
        UPDRAFT_COMPARE(*restarts, std::vector<std::string>{ "acme-app" });
        UPDRAFT_COMPARE(f_installed(w, a), std::string("1.0.0")); // not recorded until the helper is done
        UPDRAFT_COMPARE(a.db().jobsInState("handedoff").size(), std::ptrdiff_t(1));
        REQUIRE(::updraft::test::FileInfo::exists(
            selfswap::SwapDir(w.swapDir).helperCopy())); // the helper runs from the state dir
    }

    static std::string f_installed(SelfWorld& w, AgentEngine& a) { return w.f.installed(a.db()); }

public:
    void selfUpdateIsHandedOffAndConfirmedByTheNewAgent()
    {
        SelfWorld w;
        REQUIRE(selfWorld(w, 30000));
        std::vector<std::string> restarts;
        handOff(w, &restarts);
        UPDRAFT_TRY_COMPARE(swapPhase(w.swapDir), std::string("starting"), 30000);
        UPDRAFT_COMPARE(readAll(w.f.instDir() + "/bin/app.txt"), std::string("two")); // installed, not yet committed
        // the service manager starts the new binary: it holds, confirms after selfConfirmMs, the helper commits
        std::string err;
        TestEngine b(w.cfg);
        EventSpy confirmed(b);
        REQUIRE(b.start(&err));
        UPDRAFT_TRY(!::updraft::test::FileInfo::exists(w.swapDir), 30000);
        UPDRAFT_COMPARE(w.f.installed(b.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(readAll(w.f.instDir() + "/bin/app.txt"), std::string("two"));
        bool sawConfirm = false;

        for (const auto& e : confirmed)
        {
            sawConfirm |= e.name == "selfUpdateConfirmed";
        }

        REQUIRE(sawConfirm);
        UPDRAFT_COMPARE(b.db().jobsInState("handedoff").size(), std::ptrdiff_t(0));
        REQUIRE(!b.db().jobsInState("succeeded").empty());
        REQUIRE(runUntilIdle(b)); // and it works normally again
        UPDRAFT_COMPARE(w.f.installed(b.db()), std::string("2.0.0"));
    }

    // As on a Mac where its libraries were missing: the agent must stay up, not end for a helper that never starts.
    void anUpdateHelperThatDoesNotRunEndsNothing()
    {
        SelfWorld w;
        REQUIRE(selfWorld(w, 30000));
        const std::string broken = w.cfg.stateDir + "-helper";
        REQUIRE(base::Fs::writeFileAtomic(broken, "not a program"));

        for (const std::string& helper : { std::string(CMAKE_COMMAND_PATH "-is-not-there"), broken })
        {
            w.cfg.swapHelper = helper;
            std::string err;
            std::vector<std::string> restarts;
            TestEngine a(w.cfg);
            const auto hook = [&](const std::string& p)
            {
                restarts.push_back(p);
            };

            a.setRestartHook(hook);
            REQUIRE(a.start(&err));
            w.f.setPolicy(2, "2.0.0");
            REQUIRE(runUntilIdle(a));
            REQUIRE(restarts.empty());
            UPDRAFT_COMPARE(w.f.installed(a.db()), std::string("1.0.0"));
            REQUIRE(a.db().jobsInState("handedoff").empty());
            REQUIRE(!::updraft::test::FileInfo::exists(w.swapDir));
        }
    }

    void selfUpdateThatIsNeverConfirmedIsRolledBackByTheHelper()
    {
        SelfWorld w;
        REQUIRE(selfWorld(w, 1500));
        std::vector<std::string> restarts;
        handOff(w, &restarts);
        // the new agent never comes up: the helper times out and puts 1.0.0 back on its own
        UPDRAFT_TRY_COMPARE(swapPhase(w.swapDir), std::string("rolledBack"), 30000);
        UPDRAFT_COMPARE(readAll(w.f.instDir() + "/bin/app.txt"), std::string("one"));
        std::string err;
        TestEngine c(w.cfg);
        REQUIRE(c.start(&err)); // the old agent records the outcome
        REQUIRE(!::updraft::test::FileInfo::exists(w.swapDir));
        UPDRAFT_COMPARE(w.f.installed(c.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(c.db().setting("self.bad.acme-app"), std::string("2.0.0"));
        UPDRAFT_COMPARE(c.db().jobsInState("rolledback").size(), std::ptrdiff_t(1));
        REQUIRE(runUntilIdle(c)); // policy still says 2.0.0: not retried on its own
        UPDRAFT_COMPARE(w.f.installed(c.db()), std::string("1.0.0"));
        REQUIRE(!::updraft::test::FileInfo::exists(w.swapDir));
    }

#ifndef _WIN32
    void helperThatDiedIsResumedByTheNextAgent()
    {
        SelfWorld w;
        REQUIRE(selfWorld(w, 30000));
        std::vector<std::string> restarts;
        handOff(w, &restarts);
        UPDRAFT_TRY_COMPARE(swapPhase(w.swapDir), std::string("starting"), 30000);
        const std::int64_t pid = selfswap::SwapDir(w.swapDir).readState()->helperPid;
        REQUIRE(pid > 0);
        ::kill(pid_t(pid), SIGKILL); // the helper dies while it waits
        UPDRAFT_TRY(!base::Process::isAlive(pid), 5000);
        std::string err;
        TestEngine b(w.cfg); // the new agent finds it dead, restarts it, confirms
        REQUIRE(b.start(&err));
        UPDRAFT_TRY(!::updraft::test::FileInfo::exists(w.swapDir), 30000);
        UPDRAFT_COMPARE(w.f.installed(b.db()), std::string("2.0.0"));
    }
#endif

    void serviceUnitsLetTheHelperOutliveTheAgent()
    {
        ServiceSpec s
        {
            "/opt/updraft/bin/updraftd",
            "/etc/updraft/agent.json",
            Scope::System,
            {}
        };

        REQUIRE(::updraft::base::Text::contains(ServiceUnit::systemdUnit(s), "\nKillMode=process\n"));
        const std::string plist = ServiceUnit::launchdPlist(s);
        UPDRAFT_COMPARE(plistValue(plist, "AbandonProcessGroup"), std::string("<true"));
        REQUIRE(!ServiceUnit::defaultRestartCommand(Scope::System).empty());
        // an explicit umask, so installed software stays readable whatever started the service
        REQUIRE(::updraft::base::Text::contains(ServiceUnit::systemdUnit(s), "\nUMask=0022\n"));
        UPDRAFT_COMPARE(plistValue(plist, "Umask"), std::string("<integer 18"));
    }

    // Something in the way of the desktop socket: the agent runs all the same, says so, and has it later.

    void anAgentStartsWithoutItsDesktopSocket()
    {
        Fixture f;
        REQUIRE(f.init());
        AgentConfig cfg = f.config();
        cfg.desktop.enabled = true;
#ifdef _WIN32
        const std::string path = "\\\\.\\pipe\\" + ipc::Client::deskName(cfg.ipcName);
#else
        const std::string path = ipc::Client::socketPath(ipc::Client::deskName(cfg.ipcName));
#endif
#ifdef _WIN32
        const HANDLE inTheWay = CreateNamedPipeA(path.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                                 PIPE_TYPE_BYTE, 1, 0, 0, 0, nullptr);
        REQUIRE(inTheWay != INVALID_HANDLE_VALUE);
#else
        REQUIRE(writeFile(path, "in the way"));
#endif
        TestService svc(cfg);
        svc.setDeskRetry(std::chrono::milliseconds(100));
        std::string err;
        REQUIRE_MESSAGE(svc.start(&err), err);
        REQUIRE(!svc.sharesDesktop());
        ::updraft::test::IpcSession client(::updraft::test::TestLoop::loop());
        REQUIRE_MESSAGE(client.connectTo(cfg.ipcName), client.error());
        REQUIRE(!client.callSync("status").failed());
        const base::Json history = svc.engine().history(50);
        REQUIRE_MESSAGE(history.dump().find("screen sharing is off for now") != std::string::npos, history.dump());
        ::updraft::test::Wait::wait(350);
#ifdef _WIN32
        REQUIRE(!svc.sharesDesktop());
        CloseHandle(inTheWay);
#else
        UPDRAFT_COMPARE(::updraft::test::readAll(path), std::string("in the way")); // not ours to delete
        std::filesystem::remove(path);
#endif
        UPDRAFT_TRY(svc.sharesDesktop(), 5000);
    }

    void ipcChangesNeedAPrivilegedPeer()
    {
        using ipc::Peer;
        const Peer stranger{ true, 4242, false, false };
        const Peer owner{ true, 501, true, false };
        const Peer root{ true, 0, false, true };
        const Peer unknown{};

        for (const char* m : { "status", "listProducts", "history", "work", "schedules", "checkNow" })
        {
            REQUIRE(AgentService::authorize(m, stranger).empty());
        }

        for (const char* m :
        {
            "install", "rollback", "setChannel", "pause", "resume", "cancel", "stopWork", "pauseWork", "resumeWork",
            "whatever"
        })
        {
            REQUIRE(!AgentService::authorize(m, stranger).empty());
            REQUIRE(!AgentService::authorize(m, unknown).empty());
            REQUIRE(AgentService::authorize(m, owner).empty());
            REQUIRE(AgentService::authorize(m, root).empty());
        }

        // over the socket: the OS-reported identity is used (here replaced by an unprivileged one), not anything sent
        Fixture f;
        REQUIRE(f.init());
        AgentConfig cfg = f.config();
        TestService svc(cfg);
        const auto peerLookup = [&](std::intptr_t h)
        {
            Peer p = stranger;
            p.user = Peer::of(h).user;
            return p;
        };

        svc.setPeerLookup(peerLookup);
        std::string err;
        REQUIRE_MESSAGE(svc.start(&err), err.c_str());
        updraft::test::IpcSession client(updraft::test::TestLoop::loop());
        REQUIRE_MESSAGE(client.connectTo(cfg.ipcName), client.error().c_str());
        REQUIRE(client.callSync("status").error.empty());
        REQUIRE(base::Text::contains(client.callSync("pause").error, "administrator"));
        REQUIRE(base::Text::contains(client.callSync("stopWork", { { "job", base::Json(1) } }).error, "administrator"));
        REQUIRE(client.callSync("work").error.empty());
        REQUIRE(base::Text::contains(
            client.callSync("install", { { "product", "acme-app" }, { "version", "1.0.0" } }).error, "administrator"));
        REQUIRE(!svc.engine().paused());
        // the real lookup identifies this test process as the daemon's own user
        AgentConfig cfg2 = f.config();
        cfg2.ipcName += "-2";
        cfg2.stateDir += "-2";
        TestService svc2(cfg2);
        REQUIRE_MESSAGE(svc2.start(&err), err.c_str());
        updraft::test::IpcSession c2(updraft::test::TestLoop::loop());
        REQUIRE_MESSAGE(c2.connectTo(cfg2.ipcName), c2.error().c_str());
        const ipc::Reply paused = c2.callSync("pause");
        REQUIRE_MESSAGE(paused.error.empty(), paused.error.c_str());
        REQUIRE(svc2.engine().paused());
        UPDRAFT_COMPARE(c2.callSync("pauseWork", { { "command", "cmd-none" } }).error, std::string("no-job"));
        UPDRAFT_COMPARE(c2.callSync("stopWork").error, std::string("give either job or command"));
    }

    void manualInstallOfARecalledVersionIsRefused()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        std::string err;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
        f.setPolicy(1, "2.0.0", "1.0.0", { "1.0.0" });
        TestEngine a(f.config());
        REQUIRE(a.start(&err));
        REQUIRE(runUntilIdle(a));
        UPDRAFT_COMPARE(f.installed(a.db()), std::string("2.0.0"));
        REQUIRE(!a.install("acme-app", "1.0.0", &err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "recalled"), err.c_str());
        REQUIRE(!a.rollback("acme-app", "1.0.0", &err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "recalled"), err.c_str());
        REQUIRE(!a.rollback("acme-app", "3.0.0", &err)); // "rollback" to a newer version
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "not older"), err.c_str());
    }

    void manualDowngradeNeedsThePublishersConsent()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        std::string err;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        f.allowDowngrade = true;
        f.publish("1.5.0", f.makePackage("1.5.0", { { "app.txt", "one and a half" } }, &why));
        f.allowDowngrade = false;
        f.publish("2.0.0", f.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
        f.setPolicy(1, "2.0.0");
        TestEngine a(f.config());
        REQUIRE(a.start(&err));
        REQUIRE(runUntilIdle(a));
        UPDRAFT_COMPARE(f.installed(a.db()), std::string("2.0.0"));
        EventSpy done(a);
        REQUIRE(a.rollback("acme-app", "1.0.0", &err)); // accepted, then refused by 1.0.0's manifest
        UPDRAFT_TRY(!a.busy(), 30000);
        UPDRAFT_COMPARE(f.installed(a.db()), std::string("2.0.0"));
        REQUIRE(!a.db().jobsInState("failed").empty());
        REQUIRE(a.install("acme-app", "1.5.0", &err)); // published with --allow-downgrade
        UPDRAFT_TRY(!a.busy(), 30000);
        UPDRAFT_COMPARE(f.installed(a.db()), std::string("1.5.0"));
    }

    void undoingARecentUpdateNeedsNoConsent()
    {
        UndoSetup u;
        undoSetup(u, false);
        REQUIRE(u.ok);
        AgentEngine& a = *u.a;
        REQUIRE(a.rollback("acme-app", "1.0.0", &u.err)); // 1.0.0 has no downgrade_allowed
        UPDRAFT_TRY(!a.busy(), 30000);
        UPDRAFT_COMPARE(u.f.installed(a.db()), std::string("1.0.0"));
        REQUIRE_MESSAGE(a.db().jobsInState("failed").empty(), (lastFailure(a)).c_str());
        // No chain: from 1.0.0 the "previous" is now 2.0.0, so 0.9.0 still needs its own consent.
        REQUIRE(a.rollback("acme-app", "0.9.0", &u.err));
        UPDRAFT_TRY(!a.busy(), 30000);
        UPDRAFT_COMPARE(u.f.installed(a.db()), std::string("1.0.0"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(lastFailure(a), "not the version installed before"),
                        (lastFailure(a)).c_str());
    }

    void undoRefusedWhenTheReleaseSaysNoUndo()
    {
        UndoSetup u;
        undoSetup(u, true);
        REQUIRE(u.ok);
        REQUIRE(u.a->rollback("acme-app", "1.0.0", &u.err));
        UPDRAFT_TRY(!u.a->busy(), 30000);
        UPDRAFT_COMPARE(u.f.installed(u.a->db()), std::string("2.0.0"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(lastFailure(*u.a), "--no-undo"), (lastFailure(*u.a)).c_str());
    }

    void undoRefusedAfterTheWindowOrWhenTurnedOff()
    {
        {
            UndoSetup u;
            undoSetup(u, false);
            REQUIRE(u.ok);
            // pretend 2.0.0 went in four days ago
            REQUIRE(
                u.a->db().connection().execute("UPDATE jobs SET finished = ? WHERE to_ver = '2.0.0'",
                                               {
                                                   ::updraft::test::DateTime::currentDateTimeUtc().addDays(-4).toString(
                                                     ::updraft::test::DateTime::ISODateWithMs)
                                               }));
            REQUIRE(u.a->rollback("acme-app", "1.0.0", &u.err));
            UPDRAFT_TRY(!u.a->busy(), 30000);
            UPDRAFT_COMPARE(u.f.installed(u.a->db()), std::string("2.0.0"));
            REQUIRE_MESSAGE(::updraft::base::Text::contains(lastFailure(*u.a), "hours ago"),
                            (lastFailure(*u.a)).c_str());
        }

        {
            UndoSetup u;
            undoSetup(u, false, 0);
            REQUIRE(u.ok);
            REQUIRE(u.a->rollback("acme-app", "1.0.0", &u.err));
            UPDRAFT_TRY(!u.a->busy(), 30000);
            UPDRAFT_COMPARE(u.f.installed(u.a->db()), std::string("2.0.0"));
            REQUIRE_MESSAGE(::updraft::base::Text::contains(lastFailure(*u.a), "turned off"),
                            (lastFailure(*u.a)).c_str());
        }
    }

    void undoToARecalledVersionIsStillRefused()
    {
        UndoSetup u;
        undoSetup(u, false);
        REQUIRE(u.ok);
        u.f.setPolicy(2, "2.0.0", {}, { "1.0.0" }); // 1.0.0 recalled
        u.a->checkNow();
        REQUIRE(runUntilIdle(*u.a));
        REQUIRE(!u.a->rollback("acme-app", "1.0.0", &u.err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(u.err, "recalled"), u.err.c_str());
    }

    void cachePruningLeavesOtherProductsAlone()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        std::string err;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
        AgentConfig cfg = f.config();
        cfg.keepPackages = 1;
        TestEngine a(cfg);
        REQUIRE(a.start(&err));
        const std::string other = cfg.stateDir + "/cache/acme-app-helper-1.0.0-" + cfg.platform + ".upkg";
        REQUIRE(updraft::test::writeFile(other, "another product's offline-rollback package"));
        f.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(a));
        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(a));
        UPDRAFT_COMPARE(f.installed(a.db()), std::string("2.0.0"));
        REQUIRE_MESSAGE(::updraft::test::FileInfo::exists(other),
                        "pruning acme-app must not delete acme-app-helper's packages");
    }

#ifndef _WIN32
    void privilegedPathsMustBeOursAlone()
    {
        ::updraft::test::TempDir d;
        const std::string open = d.path() + "/open";
        const std::string link = d.path() + "/link";
        const std::string fine = d.path() + "/fine";
        REQUIRE((::updraft::test::Dir().mkpath(open) && ::updraft::test::Dir().mkpath(fine)));
        ::updraft::test::File::setPermissions(open, ::updraft::test::File::Permissions(0x7777)); // rwx for everyone
        REQUIRE(::updraft::test::File::link(fine, link));
        std::string why;
        REQUIRE((!::updraft::base::TrustedPath::isTrusted(open, &why) &&
                 ::updraft::base::Text::contains(why, "written by other users")));
        REQUIRE((!::updraft::base::TrustedPath::isTrusted(link, &why) &&
                 ::updraft::base::Text::contains(why, "symbolic link")));
        REQUIRE(!::updraft::base::TrustedPath::isTrusted(d.path() + "/missing", &why));
        REQUIRE_MESSAGE(::updraft::base::TrustedPath::isTrusted(fine, &why), (why).c_str());
        REQUIRE_MESSAGE(::updraft::base::TrustedPath::makePrivateDir(open, 0700, &why),
                        (why).c_str()); // ours: tightened
        UPDRAFT_COMPARE(::updraft::test::FileInfo(open).permissions() &
                            (::updraft::test::File::WriteGroup | ::updraft::test::File::WriteOther |
                             ::updraft::test::File::ReadOther),
                        ::updraft::test::File::Permissions());
        REQUIRE(!::updraft::base::TrustedPath::makePrivateDir(link, 0700, &why)); // a link is never followed
        // the agent refuses a state directory that is a link, and runs no helper from an untrusted swap directory
        Fixture f;
        REQUIRE(f.init());
        AgentConfig cfg = f.config();
        REQUIRE(::updraft::test::File::link(fine, cfg.stateDir + "-link"));
        cfg.stateDir += "-link";
        TestEngine a(cfg);
        std::string err;
        REQUIRE(!a.start(&err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "unsafe state directory"), err.c_str());
    }
#endif

#ifndef _WIN32
    void stateDirectoryIsLockedDownBeforeFirstStart()
    {
        ::updraft::test::TempDir d;
        const std::string state = d.path() + "/Updraft";
        const std::string sample = d.path() + "/sample.json";
        REQUIRE(updraft::test::writeFile(sample, "{}"));
        REQUIRE(updraft::test::writeFile(state + "/state.db", "ours"));
        REQUIRE(updraft::test::writeFile(state + "/cache/x.upkg.part", "theirs?"));
        REQUIRE(::updraft::test::File::link(d.path(), state + "/swap"));
        ::updraft::test::File::setPermissions(state, ::updraft::test::File::Permissions(0x7777));
        ::updraft::test::File::setPermissions(state + "/state.db",
                                              ::updraft::test::File::ReadOwner | ::updraft::test::File::WriteOwner);
        ::updraft::test::File::setPermissions(state + "/cache/x.upkg.part", ::updraft::test::File::Permissions(0x6666));
        std::vector<std::string> done;
        std::string err;
        REQUIRE_MESSAGE(StatePrep::prepare(state, state + "/agent.json", sample, &done, &err), err.c_str());
        REQUIRE(base::TrustedPath::isTrusted(state, &err));
        REQUIRE(::updraft::test::FileInfo::exists(state + "/state.db")); // ours and private: kept
        REQUIRE(!::updraft::test::FileInfo::exists(state + "/cache/x.upkg.part"));
        REQUIRE(!::updraft::test::FileInfo(state + "/swap").isSymLink());
        REQUIRE(::updraft::test::FileInfo::exists(state + "/agent.json"));
        REQUIRE_MESSAGE(done.size() >= 3, base::Text::join(done, "\n").c_str());
        // a second run finds nothing to do; a trusted config is kept as it is
        REQUIRE(updraft::test::writeFile(state + "/agent.json", "{\"edited\":1}"));
        ::updraft::test::File::setPermissions(state + "/agent.json",
                                              ::updraft::test::File::ReadOwner | ::updraft::test::File::WriteOwner);
        done.clear();
        REQUIRE_MESSAGE(StatePrep::prepare(state, state + "/agent.json", sample, &done, &err), err.c_str());
        REQUIRE_MESSAGE(done.empty(), base::Text::join(done, "\n").c_str());
        UPDRAFT_COMPARE(updraft::test::readAll(state + "/agent.json"), std::string("{\"edited\":1}"));
        // a state "directory" that is a link is moved aside whole and created anew
        const std::string linked = d.path() + "/linked";
        REQUIRE(::updraft::test::File::link(state, linked));
        REQUIRE_MESSAGE(StatePrep::prepare(linked, {}, {}, &done, &err), err.c_str());
        REQUIRE((::updraft::test::FileInfo(linked).isDir() && !::updraft::test::FileInfo(linked).isSymLink()));
        REQUIRE(::updraft::test::FileInfo::exists(state + "/state.db")); // the link's target was not touched
    }
#endif

    void interruptedInstallIsRolledBackOnRestart()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", { { "a.txt", "1" }, { "b.txt", "2" }, { "c.txt", "3" } }, &why);
        REQUIRE(!v1.pkg.empty());
        ::updraft::test::Dir().mkpath(f.state);
        int jobId = 0;

        {
            // a previous daemon died ("power loss") in the middle of an install
            StateDb db;
            REQUIRE(db.open((f.state + "/updraft.db")));
            jobId = db.createJob("acme-app", "install", "", "1.0.0");
            uds::CompileOptions co;
            co.target = *uds::Target::parse(Fixture::host());
            co.payloadDir = f.root + "/payload-1.0.0";
            const auto compiled = uds::compileSource(
                "t",
                std::string(
                    "Product \"acme-app\"\nName \"A\"\nVersion \"1.0.0\"\nInstallDir \"$HOME/acme\"\nSection \"s\" S /required\n  SetOutPath \"$INSTDIR\"\n  File /r \"bin\"\nSectionEnd\n"),
                co);
            REQUIRE(compiled.ok());
            uds::StateJournalSink sink(&db, jobId);
            uds::RunOptions o;
            o.system = uds::SystemContext::sandbox((f.root + "/sys"));
            o.system.home = (f.root + "/home");
            o.payloadDir = co.payloadDir;
            o.journalSink = &sink;
            o.backupDir = uds::Journal::backupDirFor(f.state, jobId);
            o.fault.crashAtOp = 1;
            const auto r = uds::Interpreter::run(*compiled.program, o);
            REQUIRE(r.crashed);
            REQUIRE(::updraft::test::FileInfo::exists(f.instDir())); // partial install is on disk
        }

        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        REQUIRE_MESSAGE(e.start(&err), err.c_str()); // start() repairs interrupted jobs
        UPDRAFT_COMPARE(e.db().job(jobId)->state, std::string("rolledback"));
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(f.instDir() + "/bin/a.txt"),
                        "the partial install must be undone");
    }

    void ipcDrivesTheEngine()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        TestService svc(cfg);
        std::string err;
        REQUIRE_MESSAGE(svc.start(&err), err.c_str());

        updraft::test::IpcSession client(updraft::test::TestLoop::loop());
        REQUIRE_MESSAGE(client.connectTo(cfg.ipcName), client.error().c_str());

        UPDRAFT_COMPARE(client.callSync("status").result["state"].asString(), std::string("idle"));
        REQUIRE(!client.callSync("nonsense").error.empty());
        REQUIRE(!client.callSync("install", { { "product", "ghost" }, { "version", "1.0.0" } }).error.empty());
        REQUIRE(
            !client.callSync("rollback", { { "product", "acme-app" } }).error.empty()); // nothing to roll back to yet

        REQUIRE(client.callSync("checkNow").error.empty());
        UPDRAFT_TRY(client.heard("jobFinished"), 30000);
        REQUIRE(client.heard("jobProgress"));
        const base::Json products = client.callSync("listProducts").result["products"];
        UPDRAFT_COMPARE(products[0]["installed"].asString(), std::string("1.0.0"));
        REQUIRE(client.callSync("history", { { "limit", 10 } }).result["events"].size() > 0);
        REQUIRE(client.callSync("pause").error.empty());
        REQUIRE(svc.engine().paused());

        // a peer that never sends a newline cannot make the daemon buffer without bound
        updraft::test::LocalSocket rude;
        REQUIRE(rude.connectTo(cfg.ipcName));

        for (int i = 0; i < 20 && rude.connected(); ++i)
        {
            rude.write(std::string(200 * 1024, 'x'));
            rude.waitForBytesWritten(200);
            ::updraft::test::Wait::wait(20);
        }

        UPDRAFT_TRY(!rude.connected(), 5000);
    }

    void serviceDefinitionsAreWellFormed()
    {
        ServiceSpec s;
        s.exePath = "/opt/Up & Draft/updraftd";
        s.configPath = "/etc/updraft/agent.json";
        const std::string plist = ServiceUnit::launchdPlist(s);
        REQUIRE(::updraft::base::Text::contains(plist, "<string>com.updraft.agent</string>"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(plist, "Up &amp; Draft"), "paths must be XML-escaped");
        REQUIRE(::updraft::base::Text::contains(plist, "<key>KeepAlive</key>"));
        const std::string unit = ServiceUnit::systemdUnit(s);
        REQUIRE(::updraft::base::Text::contains(
            unit, "ExecStart=\"/opt/Up & Draft/updraftd\" --foreground --config /etc/updraft/agent.json"));
        REQUIRE(::updraft::base::Text::contains(unit, "WantedBy=multi-user.target"));
        s.scope = Scope::User;
        REQUIRE(::updraft::base::Text::contains(ServiceUnit::systemdUnit(s), "WantedBy=default.target"));
        REQUIRE(::updraft::base::Text::contains(ServiceUnit::launchdPlist(s), "com.updraft.agent.user"));
        REQUIRE(::updraft::base::Text::contains(ServiceUnit::windowsServiceCommand(s), "--service"));
        // Haiku's launch_daemon: quotes and backslashes are escaped, and a word it would put a folder in for is refused
        s.configPath = "/boot/home/a \"b\\c";
        UPDRAFT_COMPARE(
            ServiceUnit::haikuJob(s),
            std::string(
                "service x-vnd.updraft-agent {\n\tlaunch \"/bin/env\" \"HOME=/boot/home\" \"/opt/Up & Draft/updraftd\" \"--foreground\" \"--config\" \"/boot/home/a \\\"b\\\\c\"\n}\n"));

        for (const char* bad : { "/a/$HOME/b", "/a\nservice x {" })
        {
            s.configPath = bad;
            UPDRAFT_COMPARE(ServiceUnit::haikuJob(s), std::string());
        }
    }

    // install_mode "ask": download and verify, then wait; approve installs from the cache, skip never offers that
    // version again, the policy's force_after_hours ends the wait, and recalls are never held.
    void askModeWaitsForApproval()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", { { "a", "1" } }, &why);
        const auto v2 = f.makePackage("2.0.0", { { "a", "2" } }, &why);
        const auto v3 = f.makePackage("3.0.0", { { "a", "3" } }, &why);
        f.notes = "## What's new\n\n- Faster *sync*\n- [Changelog](https://example.com/changes)";
        f.publish("1.0.0", v1);
        f.notes.clear();
        f.publish("2.0.0", v2);
        f.publish("3.0.0", v3);
        AgentConfig cfg = f.config();
        cfg.installMode = "ask";
        TestEngine e(cfg);
        std::string err;
        REQUIRE(e.start(&err));
        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));
        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        e.setClock(clock);
        EventSpy events(e);

        f.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(e));
        REQUIRE_MESSAGE(f.installed(e.db()).empty(), "ask mode must not install on its own");
        ::updraft::base::Json p = e.products()[0];
        UPDRAFT_COMPARE(p["installMode"].asString(), std::string("ask"));
        UPDRAFT_COMPARE(p["state"].asString(), std::string("awaiting-approval"));
        UPDRAFT_COMPARE(p["pending"]["version"].asString(), std::string("1.0.0"));
        REQUIRE(::updraft::base::Text::contains(p["pending"]["notes"].asString(), "Faster *sync*"));
        REQUIRE(::updraft::test::FileInfo::exists(f.state + "/cache/acme-app-1.0.0-" + Fixture::host() + ".upkg"));
        bool told = false;

        for (const auto& a : events)
        {
            if (a.name == "approvalNeeded")
            {
                told = a.params["notify"].asBool();
            }
        }

        REQUIRE(told);
        UPDRAFT_COMPARE(e.db().recentJobs(1).at(0).state, std::string("awaiting-approval"));

        // another check: still waiting, nothing downloaded again
        const std::string dl1 = "/dl/" + std::to_string(f.pkgAssetId["1.0.0"]);
        const int before = f.gh.requestsMatching(dl1).size();
        REQUIRE(runUntilIdle(e));
        REQUIRE(f.installed(e.db()).empty());
        UPDRAFT_COMPARE(f.gh.requestsMatching(dl1).size(), before);

        // "tonight" needs a maintenance window
        REQUIRE(!e.approve("acme-app", "1.0.0", "window", &err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "no maintenance window"), err.c_str());
        REQUIRE(!e.approve("acme-app", "9.9.9", "now", &err));
        REQUIRE(e.approve("acme-app", "1.0.0", "now", &err));
        UPDRAFT_TRY(!e.busy(), 30000);
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(f.gh.requestsMatching(dl1).size(), before); // installed from the verified download
        REQUIRE(!e.products()[0].contains("pending"));

        // skip: 2.0.0 is never offered again
        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(e.products()[0]["pending"]["version"].asString(), std::string("2.0.0"));
        REQUIRE(e.skip("acme-app", "2.0.0", &err));
        REQUIRE(runUntilIdle(e));
        p = e.products()[0];
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        REQUIRE(!p.contains("pending"));
        UPDRAFT_COMPARE(p["skipped"].asString(), std::string("2.0.0"));

        // a security fix: waits at most 24 hours
        f.forceAfterHours = 24;
        f.setPolicy(3, "3.0.0");
        REQUIRE(runUntilIdle(e));
        p = e.products()[0];
        UPDRAFT_COMPARE(p["pending"]["version"].asString(), std::string("3.0.0"));
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(p["pending"]["forceAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate),
                        now.addSecs(24 * 3600));
        now = now.addSecs(23 * 3600);
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        now = now.addSecs(2 * 3600);
        REQUIRE(runUntilIdle(e));
        UPDRAFT_TRY(!e.busy(), 30000);
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("3.0.0"));
        REQUIRE(!e.products()[0].contains("pending"));

        // a recall moves the machine back without asking
        f.forceAfterHours = -1;
        f.setPolicy(4, "1.0.0", {}, { "3.0.0" });
        REQUIRE(runUntilIdle(e));
        UPDRAFT_TRY(!e.busy(), 30000);
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
    }

    void approvedForTonightWaitsForTheWindow()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", { { "a", "1" } }, &why);
        f.publish("1.0.0", v1);
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.installMode = "download-only";
        cfg.maintenanceWindow = *MaintenanceWindow::fromJson(::updraft::test::JsonOps::parse(kRaw0()), nullptr);
        TestEngine e(cfg);
        std::string err;
        REQUIRE(e.start(&err));
        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));
        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        e.setClock(clock);
        EventSpy events(e);
        REQUIRE(runUntilIdle(e)); // noon, outside the window: downloads and waits anyway (only installing waits for it)
        bool told = true;

        for (const auto& a : events)
        {
            if (a.name == "approvalNeeded")
            {
                told = a.params["notify"].asBool();
            }
        }

        REQUIRE_MESSAGE(!told, "download-only tells nobody");
        UPDRAFT_COMPARE(e.products()[0]["pending"]["version"].asString(), std::string("1.0.0"));
        REQUIRE(::updraft::test::FileInfo::exists(f.state + "/cache/acme-app-1.0.0-" + Fixture::host() + ".upkg"));
        REQUIRE(e.approve("acme-app", {}, "window", &err));
        REQUIRE(runUntilIdle(e)); // noon: outside the window
        REQUIRE(f.installed(e.db()).empty());
        UPDRAFT_COMPARE(e.products()[0]["pending"]["when"].asString(), std::string("window"));
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 17), ::updraft::test::Time(2, 30));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_TRY(!e.busy(), 30000);
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
    }

    static ::updraft::base::Json pendingOf(AgentEngine& e) { return e.products()[0]["pending"]; }

    static std::string cachePkg(const Fixture& f, const std::string& v)
    {
        return f.state + "/cache/acme-app-" + v + "-" + Fixture::host() + ".upkg";
    }

    void autoModeDownloadsOutsideTheWindowAndInstallsInIt()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "a", "1" } }, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.maintenanceWindow = *MaintenanceWindow::fromJson(::updraft::test::JsonOps::parse(kRaw0()), nullptr);
        TestEngine e(cfg);
        std::string err;
        REQUIRE(e.start(&err));
        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));
        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        e.setClock(clock);
        EventSpy events(e);
        REQUIRE(runUntilIdle(e));
        REQUIRE_MESSAGE(::updraft::test::FileInfo::exists(cachePkg(f, "1.0.0")),
                        "downloaded at noon, outside the window");
        REQUIRE(f.installed(e.db()).empty());
        UPDRAFT_COMPARE(pendingOf(e)["reason"].asString(), std::string("window"));
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(pendingOf(e)["installAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 17), ::updraft::test::Time(2, 0)));
        UPDRAFT_COMPARE(e.db().product("acme-app")->state, std::string("ready"));
        bool asked = false;
        bool ready = false;

        for (const auto& a : events)
        {
            asked |= a.name == "approvalNeeded";
            ready |= a.name == "updateReady";
        }

        REQUIRE_MESSAGE((!asked && ready), "nobody is asked anything: the update is simply ready");
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 17), ::updraft::test::Time(2, 5));
        e.reevaluate(); // what the due timer does
        UPDRAFT_TRY(!e.busy() && f.installed(e.db()) == "1.0.0", 30000);
        REQUIRE((pendingOf(e).size() == 0));
    }

    void thePublishersInstallAtIsAFloorForEverybody()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "a", "1" } }, &why));
        f.channelExtra = R"(,"install_at":"2026-12-20T02:00")"; // no offset: this machine's local time
        f.policyFormat = 2;
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        REQUIRE(e.start(&err));
        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));
        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        e.setClock(clock);
        REQUIRE(runUntilIdle(e));
        REQUIRE(::updraft::test::FileInfo::exists(cachePkg(f, "1.0.0")));
        REQUIRE(f.installed(e.db()).empty());
        UPDRAFT_COMPARE(pendingOf(e)["reason"].asString(), std::string("scheduled"));
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(pendingOf(e)["installAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 20), ::updraft::test::Time(2, 0)));
        // a time the user chose that is earlier than the publisher's date does not win
        REQUIRE(e.approve("acme-app", {}, "2026-12-17T03:00", &err));
        ::updraft::test::Wait::wait(200);
        REQUIRE(f.installed(e.db()).empty());
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 18), ::updraft::test::Time(3, 0));
        e.reevaluate();
        ::updraft::test::Wait::wait(200);
        REQUIRE(f.installed(e.db()).empty());
        // the machine slept through the date: it installs on waking, not never
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 24), ::updraft::test::Time(9, 0));
        e.reevaluate();
        UPDRAFT_TRY(!e.busy() && f.installed(e.db()) == "1.0.0", 30000);
    }

    void aHostGroupScheduleAndTheAdminsSlotGateInstalls()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "a", "1" } }, &why));
        f.productExtra = R"("schedules":{"host-group:lab":{"days":["sat"],"at":"03:00","duration_minutes":60}})";
        f.policyFormat = 2;
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.hostGroups = { "lab" };
        TestEngine e(cfg);
        std::string err;
        REQUIRE(e.start(&err));
        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0)); // a Wednesday
        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        e.setClock(clock);
        REQUIRE(runUntilIdle(e));
        REQUIRE(f.installed(e.db()).empty());
        UPDRAFT_COMPARE(pendingOf(e)["reason"].asString(), std::string("scheduled"));
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(pendingOf(e)["installAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 19), ::updraft::test::Time(3, 0)));
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 19), ::updraft::test::Time(3, 20));
        e.reevaluate();
        UPDRAFT_TRY(!e.busy() && f.installed(e.db()) == "1.0.0", 30000);

        // the admin's own slot: Sundays 04:00, used instead of a maintenance window
        Fixture g;
        REQUIRE(g.init());
        g.publish("1.0.0", g.makePackage("1.0.0", { { "a", "1" } }, &why));
        g.setPolicy(1, "1.0.0");
        AgentConfig c2 = g.config();
        c2.installSchedule = *InstallSchedule::fromJson(
            ::updraft::test::JsonOps::object(
                { { "days", ::updraft::test::JsonOps::array({ "sun" }) }, { "at", "04:00" } }),
            nullptr);
        TestEngine e2(c2);
        REQUIRE(e2.start(&err));
        ::updraft::test::DateTime now2(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));
        const auto laterClock = [&]
        {
            return ::updraft::test::DateTime::toStd(now2);
        };

        e2.setClock(laterClock);
        REQUIRE(runUntilIdle(e2));
        REQUIRE(g.installed(e2.db()).empty());
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(pendingOf(e2)["installAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 20), ::updraft::test::Time(4, 0)));
        now2 = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 20), ::updraft::test::Time(4, 10));
        e2.reevaluate();
        UPDRAFT_TRY(!e2.busy() && g.installed(e2.db()) == "1.0.0", 30000);
    }

    void aUserChosenTimeInstallsThere()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "a", "1" } }, &why));
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.installMode = "ask";
        TestEngine e(cfg);
        std::string err;
        REQUIRE(e.start(&err));
        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));
        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        e.setClock(clock);
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(pendingOf(e)["reason"].asString(), std::string("approval"));
        REQUIRE(!e.approve("acme-app", {}, "next tuesday", &err));
        REQUIRE(e.approve("acme-app", {}, "2026-12-16T23:30", &err));
        ::updraft::test::Wait::wait(200);
        REQUIRE(f.installed(e.db()).empty());
        UPDRAFT_COMPARE(pendingOf(e)["reason"].asString(), std::string("scheduled"));
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(23, 31));
        e.reevaluate();
        UPDRAFT_TRY(!e.busy() && f.installed(e.db()) == "1.0.0", 30000);
    }

    void theForceClockStartsWhenThePublishersDatePasses()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "a", "1" } }, &why));
        f.forceAfterHours = 1;
        f.channelExtra = R"(,"install_at":"2026-12-20T02:00:00Z")";
        f.policyFormat = 2;
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.installMode = "ask";
        TestEngine e(cfg);
        std::string err;
        REQUIRE(e.start(&err));
        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));
        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        e.setClock(clock);
        REQUIRE(runUntilIdle(e));
        // held since Dec 16, but the hour starts at the publisher's date, not when it was downloaded
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(pendingOf(e)["forceAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate)
                            .toUTC(),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 20), ::updraft::test::Time(3, 0),
                                                  ::updraft::test::DateTime::UTC));
        now = ::updraft::test::DateTime::fromString("2026-12-20T02:30:00Z", ::updraft::test::DateTime::ISODate);
        e.reevaluate();
        ::updraft::test::Wait::wait(300);
        REQUIRE_MESSAGE(f.installed(e.db()).empty(), "the date has passed but not the hour after it");
        now = ::updraft::test::DateTime::fromString("2026-12-20T03:30:00Z", ::updraft::test::DateTime::ISODate);
        e.reevaluate();
        UPDRAFT_TRY(!e.busy() && f.installed(e.db()) == "1.0.0", 30000);
    }

    void aPreDownloadCannotBeApprovedAsIfItWereAnUpdate()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "a", "1" } }, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", { { "a", "2" } }, &why));
        f.channelExtra = R"(,"next":"2.0.0")";
        f.policyFormat = 2;
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        REQUIRE(e.start(&err));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(pendingOf(e)["reason"].asString(), std::string("next"));
        REQUIRE(!e.approve("acme-app", {}, "now", &err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "agent install"), err.c_str());
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
    }

    void predownloadFetchesTheTargetBeforeTheRolloutReachesThisMachine()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "a", "1" } }, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", { { "a", "2" } }, &why));
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        REQUIRE(e.start(&err));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        // 2.0.0 is rolled out to nobody yet, but announced as pre-downloadable
        f.rolloutPct = 0;
        f.channelExtra = R"(,"predownload":true)";
        f.policyFormat = 2;
        f.setPolicy(2, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        REQUIRE_MESSAGE(::updraft::test::FileInfo::exists(cachePkg(f, "2.0.0")), "downloaded ahead of the rollout");
        UPDRAFT_COMPARE(pendingOf(e)["version"].asString(), std::string("2.0.0"));
        UPDRAFT_COMPARE(pendingOf(e)["reason"].asString(), std::string("rollout"));
        REQUIRE_MESSAGE(
            (e.db().product("acme-app")->state != "awaiting-approval" && e.db().product("acme-app")->state != "ready"),
            "not an update for this machine yet");
        // the rollout widens: it installs without being asked and without fetching again
        ::updraft::test::File::remove(f.state + "/cache/.marker");
        f.rolloutPct = 100;
        f.setPolicy(3, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_TRY(!e.busy() && f.installed(e.db()) == "2.0.0", 30000);
        REQUIRE((pendingOf(e).size() == 0));
    }

    void anAnnouncedNextVersionIsFetchedAndHeldWithoutTargetingIt()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "a", "1" } }, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", { { "a", "2" } }, &why));
        f.channelExtra = R"(,"next":"2.0.0")";
        f.policyFormat = 2;
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        REQUIRE(e.start(&err));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        REQUIRE(::updraft::test::FileInfo::exists(cachePkg(f, "2.0.0")));
        UPDRAFT_COMPARE(pendingOf(e)["reason"].asString(), std::string("next"));
        // the day comes: the channel moves to 2.0.0 and it installs from the cache
        f.channelExtra.clear();
        f.policyFormat = 0;
        f.setPolicy(2, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_TRY(!e.busy() && f.installed(e.db()) == "2.0.0", 30000);
    }

    void aRecallWhileAReleaseIsReadyDropsIt()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "a", "1" } }, &why));
        f.publish("2.0.0", f.makePackage("2.0.0", { { "a", "2" } }, &why));
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        REQUIRE(e.start(&err));
        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));
        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        e.setClock(clock);
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        f.channelExtra = R"(,"install_at":"2026-12-20T02:00")";
        f.policyFormat = 2;
        f.setPolicy(2, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(pendingOf(e)["version"].asString(), std::string("2.0.0"));
        UPDRAFT_COMPARE(pendingOf(e)["reason"].asString(), std::string("scheduled"));
        f.setPolicy(3, "1.0.0", {}, { "2.0.0" }); // 2.0.0 is recalled before its date
        REQUIRE(runUntilIdle(e));
        REQUIRE((pendingOf(e).size() == 0));
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 21), ::updraft::test::Time(9, 0));
        e.reevaluate();
        ::updraft::test::Wait::wait(300);
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
    }

    void aPolicyFromANewerFormatIsRefusedAndTheOldOneKeepsWorking()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        f.publish("1.0.0", f.makePackage("1.0.0", { { "a", "1" } }, &why));
        f.setPolicy(1, "1.0.0");
        TestEngine e(f.config());
        std::string err;
        REQUIRE(e.start(&err));
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        f.publish("2.0.0", f.makePackage("2.0.0", { { "a", "2" } }, &why));
        f.policyFormat = 9;
        f.setPolicy(2, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
    }

    void maintenanceWindowAndMeteredDeferAutomaticWorkOnly()
    {
        Fixture f;
        REQUIRE(f.init());
        std::string why;
        const auto v1 = f.makePackage("1.0.0", { { "a", "1" } }, &why);
        const auto v2 = f.makePackage("2.0.0", { { "a", "2" } }, &why);
        f.publish("1.0.0", v1);
        f.publish("2.0.0", v2);
        f.setPolicy(1, "1.0.0");
        AgentConfig cfg = f.config();
        cfg.maintenanceWindow = *MaintenanceWindow::fromJson(::updraft::test::JsonOps::parse(kRaw0()), nullptr);
        TestEngine e(cfg);
        std::string err;
        REQUIRE(e.start(&err));
        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));
        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        e.setClock(clock);
        bool metered = false;
        const auto meteredProbe = [&]
        {
            return metered;
        };

        e.setMeteredProbe(meteredProbe);

        REQUIRE(runUntilIdle(e)); // noon: outside the window
        REQUIRE_MESSAGE(f.installed(e.db()).empty(), "automatic install must wait for the window");
        UPDRAFT_COMPARE(e.status()["deferred"].asString(), std::string("outside the maintenance window"));
        REQUIRE(!e.products()[0]["target"].asString().empty()); // the GUI still sees what is pending

        // a manual request is never deferred
        REQUIRE(e.install("acme-app", "1.0.0", &err));
        UPDRAFT_TRY(!e.busy(), 30000);
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));

        // 03:00 but on a metered link: still held
        f.setPolicy(2, "2.0.0");
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(3, 0));
        metered = true;
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(e.status()["deferred"].asString(), std::string("metered connection"));

        metered = false;
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("2.0.0"));
    }

    void windowAndProxyParsing()
    {
        std::string err;
        const auto w = *MaintenanceWindow::fromJson(::updraft::test::JsonOps::parse(kRaw1()), nullptr);
        auto at = [](int y, int m, int d, int h, int mi)
        {
            return ::updraft::test::DateTime::toStd(
                ::updraft::test::DateTime(::updraft::test::Date(y, m, d), ::updraft::test::Time(h, mi)));
        };

        REQUIRE(w.contains(at(2026, 12, 19, 23, 0))); // Saturday 23:00
        REQUIRE(w.contains(at(2026, 12, 20, 3, 59))); // ...still the Saturday-night window on Sunday morning
        REQUIRE(!w.contains(at(2026, 12, 20, 4, 0)));
        REQUIRE(!w.contains(at(2026, 12, 20, 23, 0))); // Sunday night: not a listed day
        REQUIRE(!w.contains(at(2026, 12, 19, 12, 0)));
        REQUIRE(MaintenanceWindow{}.contains(at(2026, 1, 1, 0, 0))); // no window configured = always
        REQUIRE(!MaintenanceWindow::fromJson(::updraft::test::JsonOps::parse(kRaw2()), nullptr));
        REQUIRE(!MaintenanceWindow::fromJson(::updraft::test::JsonOps::parse(kRaw3()), nullptr));

        std::string perr;
        const auto http = ProxySpec::parse("http://us%40er:p%3Aw@Proxy.Corp:8080", &perr);
        REQUIRE((http && http->type == ProxySpec::Type::Http && http->port == 8080 && http->user == "us@er" &&
                 http->password == "p:w" && http->host == "proxy.corp"));
        REQUIRE((ProxySpec::parse("socks5://10.0.0.1", &perr)->port == 1080 &&
                 ProxySpec::parse("https://p", &perr)->port == 443));
        REQUIRE((!ProxySpec::parse("ftp://x", &perr) && !ProxySpec::parse("nonsense", &perr)));
        const auto cfg = AgentConfig::fromJson(kRaw4(), &err);
        REQUIRE_MESSAGE(cfg, err.c_str());
        UPDRAFT_COMPARE(cfg->maxBytesPerSec, std::int64_t(524288));
        REQUIRE((!cfg->deferOnMetered && cfg->proxy && cfg->maintenanceWindow.enabled));
        REQUIRE(!AgentConfig::fromJson(kRaw5(), &err));
        const auto direct = AgentConfig::fromJson(
            R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","proxy":"none"})", &err);
        REQUIRE((direct && direct->noProxy && !direct->proxy && !cfg->noProxy));
    }

    // An expired policy starts nothing new, keeps what is installed and what was recalled, and a newer one takes over.
    void anExpiredPolicyStartsNothingNew()
    {
        Fixture f;
        std::string why;
        REQUIRE(f.init());

        for (const char* v : { "1.0.0", "2.0.0", "3.0.0" })
        {
            f.publish(v, f.makePackage(v, { { "app.txt", v } }, &why));
        }

        AgentConfig cfg = f.config();
        TestEngine e(cfg);
        std::atomic<int> days{ 0 };
        const auto clock = [&days]
        {
            return base::Time::now() + std::chrono::hours(24 * days.load());
        };

        e.setClock(clock);
        std::string err;
        REQUIRE(e.start(&err));
        const auto until = [](int d)
        {
            return "\"expires\":\"" + base::Time::toIso(base::Time::now() + std::chrono::hours(24 * d)) + "\",";
        };

        f.topExtra = until(10);
        f.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        REQUIRE(e.status().contains("policyExpires"));

        f.topExtra = until(-1); // newer, but already over: the one in force stays
        f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        REQUIRE(base::Text::contains(e.status()["lastCheckError"].asString(), "expired"));
        UPDRAFT_COMPARE(e.db().currentPolicySerial().value_or(0), std::int64_t(1));

        f.topExtra = until(20);
        f.setPolicy(3, "2.0.0", "1.0.0", { "3.0.0" });
        days = 30; // held back until it was over
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        days = 0;
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("2.0.0"));
        REQUIRE(e.status()["lastCheckError"].asString().empty());
        days = 30; // the stored one runs out: said, and its recalls still hold
        REQUIRE(runUntilIdle(e));
        REQUIRE(base::Text::contains(e.status()["lastCheckError"].asString(), "expired"));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("2.0.0"));
        REQUIRE(!e.install("acme-app", "3.0.0", &err));
        REQUIRE(base::Text::contains(err, "recalled"));
        f.topExtra = until(60);
        f.setPolicy(4, "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
    }

    void aFreshMachineRefusesAnOldPolicy()
    {
        Fixture f;
        std::string why;
        std::string err;
        REQUIRE(f.init());
        f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        AgentConfig cfg = f.config();
        cfg.minPolicySerial = 5;
        TestEngine e(cfg);
        REQUIRE(e.start(&err));
        f.setPolicy(4, "1.0.0");
        REQUIRE(runUntilIdle(e));
        REQUIRE(f.installed(e.db()).empty());
        REQUIRE(base::Text::contains(e.status()["lastCheckError"].asString(), "older than the 5"));
        f.setPolicy(5, "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        REQUIRE(!AgentConfig::fromJson(
            R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","min_policy_serial":-1})", &err));
        REQUIRE(!AgentConfig::fromJson(
            R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","min_policy_serial":"5"})", &err));
        UPDRAFT_COMPARE(AgentConfig::fromJson(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                              R"(","min_policy_serial":7})",
                                              &err)
                            ->minPolicySerial,
                        std::int64_t(7));
    }

    void configParsingIsStrict()
    {
        std::string err;
        REQUIRE(!AgentConfig::fromJson("{", &err));
        REQUIRE(!AgentConfig::fromJson(cfgNoKey(), &err)); // no public key: never run unsigned
        REQUIRE(base::Text::contains(err, "root_certificate"));
        REQUIRE(!AgentConfig::fromJson(cfgInsecureApi(), &err));
        const auto ok = AgentConfig::fromJson(cfgGood(), &err);
        REQUIRE_MESSAGE(ok, err.c_str());
        UPDRAFT_COMPARE(ok->products.at(0).healthCheck, (std::vector<std::string>{ "x", "y" }));
        REQUIRE(!AgentConfig::fromJson(cfgBadProduct(), &err));
        UPDRAFT_COMPARE(ok->installMode, std::string("auto"));
        const auto ask = AgentConfig::fromJson(
            R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
            R"(","install_mode":"ask","products":[{"name":"p","repo":"o/r","install_mode":"download-only"}]})",
            &err);
        REQUIRE_MESSAGE(ask, err.c_str());
        UPDRAFT_COMPARE(ask->installMode, std::string("ask"));
        UPDRAFT_COMPARE(ask->products.at(0).installMode, std::string("download-only"));
        REQUIRE(!AgentConfig::fromJson(
            R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT R"(","install_mode":"sometimes"})", &err));
        REQUIRE(base::Text::contains(err, "install_mode"));
        REQUIRE(!AgentConfig::fromJson(R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                                       R"(","products":[{"name":"p","repo":"o/r","install_mode":"later"}]})",
                                       &err));
    }
};

UPDRAFT_CASE(TstAgent, upgradeThenRecallDowngradesFromCache)
UPDRAFT_CASE(TstAgent, onlyWhatMattersIsWrittenDown)
UPDRAFT_CASE(TstAgent, aQueuedVersionIsAskedAgain)
UPDRAFT_CASE(TstAgent, aStoppedInstallRollsBack)
UPDRAFT_CASE(TstAgent, aPausedInstallHoldsBetweenSteps)
UPDRAFT_CASE(TstAgent, aPauseEndsByItselfAtItsTimeLimit)
UPDRAFT_CASE(TstAgent, aPausedInstallDoesNotHoldUpShutdown)
UPDRAFT_CASE(TstAgent, refusesPoliciesApprovedByAnotherKey)
UPDRAFT_CASE(TstAgent, refusesTamperedPackagesAndBadManifests)
UPDRAFT_CASE(TstAgent, failingHealthCheckRollsBackAutomatically)
UPDRAFT_CASE(TstAgent, healthCheckThatCannotStartRollsBack)
UPDRAFT_CASE(TstAgent, deltaUpdateDownloadsOnlyTheDifference)
UPDRAFT_CASE(TstAgent, deltaIsSkippedWhenTheBasePackageIsNotCached)
UPDRAFT_CASE(TstAgent, selfUpdateIsHandedOffAndConfirmedByTheNewAgent)
UPDRAFT_CASE(TstAgent, anUpdateHelperThatDoesNotRunEndsNothing)
UPDRAFT_CASE(TstAgent, selfUpdateThatIsNeverConfirmedIsRolledBackByTheHelper)
#ifndef _WIN32
UPDRAFT_CASE(TstAgent, helperThatDiedIsResumedByTheNextAgent)
#endif
UPDRAFT_CASE(TstAgent, serviceUnitsLetTheHelperOutliveTheAgent)
UPDRAFT_CASE(TstAgent, anAgentStartsWithoutItsDesktopSocket)
UPDRAFT_CASE(TstAgent, ipcChangesNeedAPrivilegedPeer)
UPDRAFT_CASE(TstAgent, manualInstallOfARecalledVersionIsRefused)
UPDRAFT_CASE(TstAgent, manualDowngradeNeedsThePublishersConsent)
UPDRAFT_CASE(TstAgent, undoingARecentUpdateNeedsNoConsent)
UPDRAFT_CASE(TstAgent, undoRefusedWhenTheReleaseSaysNoUndo)
UPDRAFT_CASE(TstAgent, undoRefusedAfterTheWindowOrWhenTurnedOff)
UPDRAFT_CASE(TstAgent, undoToARecalledVersionIsStillRefused)
UPDRAFT_CASE(TstAgent, cachePruningLeavesOtherProductsAlone)
#ifndef _WIN32
UPDRAFT_CASE(TstAgent, privilegedPathsMustBeOursAlone)
UPDRAFT_CASE(TstAgent, stateDirectoryIsLockedDownBeforeFirstStart)
#endif
UPDRAFT_CASE(TstAgent, interruptedInstallIsRolledBackOnRestart)
UPDRAFT_CASE(TstAgent, ipcDrivesTheEngine)
UPDRAFT_CASE(TstAgent, serviceDefinitionsAreWellFormed)
UPDRAFT_CASE(TstAgent, askModeWaitsForApproval)
UPDRAFT_CASE(TstAgent, approvedForTonightWaitsForTheWindow)
UPDRAFT_CASE(TstAgent, autoModeDownloadsOutsideTheWindowAndInstallsInIt)
UPDRAFT_CASE(TstAgent, thePublishersInstallAtIsAFloorForEverybody)
UPDRAFT_CASE(TstAgent, aHostGroupScheduleAndTheAdminsSlotGateInstalls)
UPDRAFT_CASE(TstAgent, aUserChosenTimeInstallsThere)
UPDRAFT_CASE(TstAgent, theForceClockStartsWhenThePublishersDatePasses)
UPDRAFT_CASE(TstAgent, aPreDownloadCannotBeApprovedAsIfItWereAnUpdate)
UPDRAFT_CASE(TstAgent, predownloadFetchesTheTargetBeforeTheRolloutReachesThisMachine)
UPDRAFT_CASE(TstAgent, anAnnouncedNextVersionIsFetchedAndHeldWithoutTargetingIt)
UPDRAFT_CASE(TstAgent, aRecallWhileAReleaseIsReadyDropsIt)
UPDRAFT_CASE(TstAgent, aPolicyFromANewerFormatIsRefusedAndTheOldOneKeepsWorking)
UPDRAFT_CASE(TstAgent, maintenanceWindowAndMeteredDeferAutomaticWorkOnly)
UPDRAFT_CASE(TstAgent, windowAndProxyParsing)
UPDRAFT_CASE(TstAgent, configParsingIsStrict)
UPDRAFT_CASE(TstAgent, anExpiredPolicyStartsNothingNew)
UPDRAFT_CASE(TstAgent, aFreshMachineRefusesAnOldPolicy)
UPDRAFT_CASE(TstAgent, installsInARowAreCounted)
UPDRAFT_CASE(TstAgent, theServersWordTakesNoMachineBack)
