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
#include "updraft/agent/StatePrep.h"
#include "updraft/agent/WorkControl.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/Removal.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/base/Xml.h"
#include "updraft/base/XmlElement.h"
#include "updraft/machine_care/ServiceManager.h"
#include "updraft/machine_care/ServiceSpec.h"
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
    UVERIFY(u.fixture.init());

    std::string why;

    u.fixture.publish("0.9.0", u.fixture.makePackage("0.9.0", { { "app.txt", "zero" } }, &why));
    u.fixture.publish("1.0.0", u.fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
    u.fixture.noUndo = noUndoOn2;
    u.fixture.publish("2.0.0", u.fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
    u.fixture.noUndo = false;
    u.fixture.setPolicy(1, "1.0.0");

    AgentConfig cfg = u.fixture.config();
    cfg.undoWindowHours = windowHours;

    u.engine = std::make_unique<TestEngine>(cfg);
    UVERIFY(u.engine->start(&u.err));
    UVERIFY(runUntilIdle(*u.engine));
    UCOMPARE(u.fixture.installed(u.engine->db()), std::string("1.0.0"));
    UVERIFY(u.engine->install("acme-app", "2.0.0", &u.err)); // the update to undo
    UTRY(!u.engine->busy(), 30000);
    UCOMPARE(u.fixture.installed(u.engine->db()), std::string("2.0.0"));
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
            Fixture fixture;

            REQUIRE(fixture.init());

            std::string why;
            std::string all;

            fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "a", "1" } }, &why));
            fixture.setPolicy(1, "1.0.0");

            AgentConfig config = fixture.config();
            config.log.level = level;
            TestEngine engine(config);

            REQUIRE(engine.start(&why));
            REQUIRE(runUntilIdle(engine));
            engine.record("warn", {}, "command 7: refused");
            engine.log("warn", {}, "a small thing");
            engine.log("error", {}, "a bad thing");

            for (const base::Json& h : engine.history(100))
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
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        for (const std::string version : { "1.0.0", "2.0.0" })
        {
            const auto package = fixture.makePackage(version, { { "app.txt", version } }, &why);

            REQUIRE_MESSAGE(!package.pkg.empty(), why.c_str());
            fixture.publish(version, package);
        }

        TestEngine engine(fixture.config());

        REQUIRE_MESSAGE(engine.start(&why), why.c_str());

        EventSpy events(engine);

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

        fixture.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(counted().size(), 1); // a single one is not counted
        REQUIRE_MESSAGE(engine.install("acme-app", "2.0.0", &why), why.c_str());
        REQUIRE_MESSAGE(engine.install("acme-app", "1.0.0", &why), why.c_str());
        REQUIRE(runUntilIdle(engine));

        const auto two = counted();

        REQUIRE((two.contains({ 1, 2 }) && two.contains({ 2, 2 })));

        for (const auto& [number, of] : two)
        {
            REQUIRE_MESSAGE((of == 2 || (of == 0 && number == 0)), number);
        }

        REQUIRE_MESSAGE(engine.install("acme-app", "2.0.0", &why), why.c_str());
        REQUIRE(runUntilIdle(engine));
        REQUIRE((counted() == std::set<std::pair<std::int64_t, std::int64_t>>{ { 0, 0 } })); // the count starts again
    }

    void upgradeThenRecallDowngradesFromCache()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" }, { "old-only.txt", "gone in v2" } }, &why);

        REQUIRE_MESSAGE(!v1.pkg.empty(), (why).c_str());

        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" }, { "new.txt", "added in v2" } }, &why);

        REQUIRE_MESSAGE(!v2.pkg.empty(), (why).c_str());
        fixture.publish("1.0.0", v1);
        fixture.publish("2.0.0", v2);

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE_MESSAGE(engine.start(&err), err.c_str());

        EventSpy finished(engine);

        fixture.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));

        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(engine.db().product("acme-app")->previousVersion, std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("two"));
        REQUIRE(::updraft::test::FileInfo::exists(fixture.instDir() + "/bin/new.txt"));
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(fixture.instDir() + "/bin/old-only.txt"),
                        "a file the new version no longer ships must be removed");
        REQUIRE(
            ::updraft::test::FileInfo::exists(fixture.state + "/cache/acme-app-1.0.0-" + Fixture::host() + ".upkg"));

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

        const std::string v1Dl = "/dl/" + std::to_string(fixture.pkgAssetId["1.0.0"]);
        const int dlBefore = fixture.gh.requestsMatching(v1Dl).size();

        fixture.setPolicy(3, "1.0.0", {}, { "2.0.0" });
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));
        REQUIRE(::updraft::test::FileInfo::exists(fixture.instDir() + "/bin/old-only.txt"));
        REQUIRE(!::updraft::test::FileInfo::exists(fixture.instDir() + "/bin/new.txt"));
        UPDRAFT_COMPARE(fixture.gh.requestsMatching(v1Dl).size(),
                        dlBefore); // v1 package restored from the local cache: not downloaded again
        UPDRAFT_COMPARE(engine.db().jobsInState("running").size(), 0);

        fixture.setPolicy(2, "2.0.0"); // a validly signed but older policy (replay)
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(engine.status()["lastCheckError"].asString(), "older"),
                        (engine.status()["lastCheckError"].asString()).c_str());
    }

    // Somebody has the fleet server and its key: what is on the machine stays, whichever way it is asked to go back.
    void theServersWordTakesNoMachineBack()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        const std::string server = fixture.fleet.service("server", { Right::kPolicy, Right::kSettings });
        std::string why;

        for (const std::string version : { "0.9.0", "1.0.0", "2.0.0" })
        {
            fixture.publish(version, fixture.makePackage(version, { { "app.txt", version } }, &why));
        }

        TestEngine engine(fixture.config());

        REQUIRE_MESSAGE(engine.start(&why), why);

        int serial = 0;

        const auto says = [&](const std::string& version, const std::vector<std::string>& recalled = {})
        {
            fixture.setPolicy(++serial, version, {}, recalled, server);
            REQUIRE(runUntilIdle(engine));
            REQUIRE_MESSAGE(engine.status()["lastCheckError"].asString().empty(),
                            engine.status()["lastCheckError"].asString());
            return fixture.installed(engine.db());
        };

        const auto word = [&](const std::string& key, const std::string& from, const std::string& to)
        {
            const auto now = std::chrono::floor<std::chrono::seconds>(base::Time::now());
            const auto signature =
                StepBack::sign({ "acme-app", from, to, now, now + std::chrono::hours(48) }, key, &why);

            REQUIRE_MESSAGE(signature, why);
            fixture.topExtra =
                R"("step_backs":)" +
                base::Json(
                    base::Json::Array
                    {
                        base::Json().set("document", signature->document).set("signatures", signature->signatures)
                    })
                    .dump() +
                ",";
        };

        UPDRAFT_COMPARE(says("1.0.0"), std::string("1.0.0"));
        UPDRAFT_COMPARE(says("2.0.0"), std::string("2.0.0"));              // forward it may
        UPDRAFT_COMPARE(says("1.0.0"), std::string("2.0.0"));              // a lowered channel
        UPDRAFT_COMPARE(says("1.0.0", { "2.0.0" }), std::string("2.0.0")); // a recall
        fixture.productExtra = R"("pins":{"machine:machine-1":"1.0.0"})";
        UPDRAFT_COMPARE(says("2.0.0"), std::string("2.0.0")); // a pin
        fixture.productExtra = R"("platform_overrides":{")" + Fixture::host() + R"(":{"stable":"1.0.0"}})";
        UPDRAFT_COMPARE(says("2.0.0"), std::string("2.0.0"));
        fixture.productExtra.clear();

        const base::Json status = engine.products(); // and the window says why

        REQUIRE_MESSAGE(base::Text::contains(status.dump(), "needsPerson"), status.dump());
        word(server, "2.0.0", "1.0.0");
        UPDRAFT_COMPARE(says("1.0.0"), std::string("2.0.0")); // its own word for it
        word(fixture.keys.secretKey, "2.0.0", "0.9.0");
        UPDRAFT_COMPARE(says("1.0.0"), std::string("2.0.0")); // a person's, for another version
        word(fixture.keys.secretKey, "2.0.0", "1.0.0");
        UPDRAFT_COMPARE(says("1.0.0", { "2.0.0" }), std::string("1.0.0"));

        // Removed, and an older one put there afterwards
        fixture.topExtra.clear();
        REQUIRE(engine.db().removeProduct(engine.db().createJob("acme-app", "uninstall", "1.0.0", ""), "acme-app", {}));
        REQUIRE(engine.db().setSetting(Removal::hadKey("acme-app"), "1.0.0"));
        UPDRAFT_COMPARE(says("0.9.0"), std::string());
        word(fixture.keys.secretKey, "1.0.0", "0.9.0");
        UPDRAFT_COMPARE(says("0.9.0"), std::string("0.9.0"));
    }

    // The work list's install job: its number, phase and state.
    static base::Json installWork(AgentEngine& e)
    {
        const base::Json all = e.work().list();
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
        Fixture fixture;

        REQUIRE(fixture.init());

        const std::string server = fixture.fleet.service("server", { Right::kPolicy });
        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE_MESSAGE(engine.start(&err), err);
        REQUIRE(slowUpgrade(fixture, engine));
        fixture.sectionExtra.clear();
        fixture.publish("1.5.0", fixture.makePackage("1.5.0", { { "app.txt", "between" } }, &err));
        fixture.setPolicy(2, "1.5.0", {}, {}, server);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(engine.db().currentPolicySerial().value_or(0), std::int64_t(2));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
    }

    // Stopped while it installs, the update stops before its next step and everything it changed is rolled back.
    void aStoppedInstallRollsBack()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        REQUIRE(slowUpgrade(fixture, engine));

        const int job = int(installWork(engine)["job"].asInt());

        UPDRAFT_COMPARE(engine.work().controlJob(fleet::JobControl::Op::Resume, job).refusal,
                        std::string("not-paused"));

        const auto controlJob = engine.work().controlJob(fleet::JobControl::Op::Stop, job);

        REQUIRE(controlJob.refusal.empty());
        REQUIRE(controlJob.pending);
        UPDRAFT_TRY(!engine.busy(), 20000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));
        REQUIRE(!::updraft::test::FileInfo::exists(fixture.instDir() + "/bin/new.txt"));
        UPDRAFT_COMPARE(engine.db().jobsInState("rolledback").size(), std::size_t(1));
        UPDRAFT_COMPARE(engine.work().controlJob(fleet::JobControl::Op::Stop, job).refusal, std::string("no-job"));
    }

    // The tray app's pause has no command to end with: it lasts at most kMaxPauseHours, then the install goes on.
    void aPauseEndsByItselfAtItsTimeLimit()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::atomic<int> hoursAhead{ 0 }; // the engine's clock offset; declared first so it outlives the engine
        TestEngine engine(fixture.config());

        const auto clock = [&hoursAhead]
        {
            return base::Time::now() + std::chrono::hours(hoursAhead.load());
        };

        engine.setClock(clock);
        engine.work().setCheckEvery(std::chrono::milliseconds(50));

        std::string err;

        REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        REQUIRE(slowUpgrade(fixture, engine));

        const int job = int(installWork(engine)["job"].asInt());

        UPDRAFT_COMPARE(installWork(engine)["can"].dump(),
                        std::string(R"(["stop","pause"])")); // what the tray app offers
        REQUIRE(engine.work().controlJob(fleet::JobControl::Op::Pause, job).pending);
        UPDRAFT_TRY_COMPARE(installWork(engine)["state"].asString(), std::string("paused"), 10000);
        UPDRAFT_COMPARE(installWork(engine)["can"].dump(), std::string(R"(["stop","resume"])"));
        UPDRAFT_COMPARE(installWork(engine)["product"].asString(), std::string("acme-app"));
        hoursAhead = WorkControl::kMaxPauseHours - 1;
        ::updraft::test::Wait::wait(400);
        UPDRAFT_COMPARE(installWork(engine)["state"].asString(), std::string("paused")); // within the limit it holds
        REQUIRE(engine.busy());
        hoursAhead = WorkControl::kMaxPauseHours + 1;
        UPDRAFT_TRY(!engine.busy(), 20000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));

        bool said = false;

        for (const base::Json& h : engine.history(50))
        {
            said |= base::Text::contains(h["message"].asString(), "reached its time limit");
        }

        REQUIRE(said);
    }

    // Paused, the install holds before its next step (and says so); resumed, it finishes as if never paused.
    void aPausedInstallHoldsBetweenSteps()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE_MESSAGE(engine.start(&err), err.c_str());

        EventSpy events(engine);

        REQUIRE(slowUpgrade(fixture, engine));

        const int job = int(installWork(engine)["job"].asInt());

        REQUIRE(engine.work().controlJob(fleet::JobControl::Op::Pause, job).pending);
        UPDRAFT_COMPARE(engine.work().controlJob(fleet::JobControl::Op::Pause, job).refusal,
                        std::string("already-paused"));
        UPDRAFT_TRY(installWork(engine)["state"].asString() == "paused", 10000);
        REQUIRE(events.contains("jobPaused"));
        UPDRAFT_COMPARE(engine.db().jobsInState("paused").size(), std::size_t(1));

        const auto done = []
        {
            return false;
        };

        updraft::test::Wait::waitFor(done,
                                     2500); // longer than the rest of the install
        REQUIRE(engine.busy());
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE(engine.work().controlJob(fleet::JobControl::Op::Resume, job).refusal.empty());
        UPDRAFT_TRY(!engine.busy(), 20000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("two"));
        UPDRAFT_COMPARE(engine.work().controlJob(fleet::JobControl::Op::Pause, 999).refusal, std::string("no-job"));
        UPDRAFT_COMPARE(engine.work().controlCommand(fleet::JobControl::Op::Pause, "cmd-nothing").refusal,
                        std::string("no-job"));
    }

    // An engine that goes away while an install holds does not wait for a resume that will never come.
    void aPausedInstallDoesNotHoldUpShutdown()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        auto engine = std::make_unique<TestEngine>(fixture.config());
        std::string err;

        REQUIRE_MESSAGE(engine->start(&err), err.c_str());
        REQUIRE(slowUpgrade(fixture, *engine));
        REQUIRE(
            engine->work().controlJob(fleet::JobControl::Op::Pause, int(installWork(*engine)["job"].asInt())).pending);
        UPDRAFT_TRY(installWork(*engine)["state"].asString() == "paused", 10000);

        const auto start = std::chrono::steady_clock::now();

        engine.reset();
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    }

    void refusesPoliciesApprovedByAnotherKey()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "a", "1" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.setPolicy(1, "1.0.0", {}, {}, ::updraft::base::Crypto::generateKeyPair().secretKey);

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE(engine.start(&err));
        REQUIRE(runUntilIdle(engine));
        REQUIRE(fixture.installed(engine.db()).empty());
        REQUIRE(::updraft::base::Text::contains(engine.status()["lastCheckError"].asString(), "refused"));
        REQUIRE(!::updraft::test::FileInfo::exists(fixture.instDir()));
    }

    void refusesTamperedPackagesAndBadManifests()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "a", "1" } }, &why);

        fixture.publish("1.0.0", v1, /*tamperSha=*/true);
        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE(engine.start(&err));
        REQUIRE(runUntilIdle(engine));
        REQUIRE_MESSAGE(fixture.installed(engine.db()).empty(),
                        "a package that does not match its signed hash must never be installed");
        REQUIRE(!::updraft::test::FileInfo::exists(fixture.instDir()));

        // manifest signed by the wrong key
        Fixture otherFixture;

        REQUIRE(otherFixture.init());

        const auto package = otherFixture.makePackage("1.0.0", { { "a", "1" } }, &why);

        otherFixture.publish("1.0.0", package, false, ::updraft::base::Crypto::generateKeyPair().secretKey);
        otherFixture.setPolicy(1, "1.0.0");

        TestEngine e2(otherFixture.config());

        REQUIRE(e2.start(&err));
        REQUIRE(runUntilIdle(e2));
        REQUIRE(otherFixture.installed(e2.db()).empty());
        REQUIRE((::updraft::base::Text::contains(e2.history(20)[0]["message"].asString(), "signature") ||
                 ::updraft::base::Text::contains(e2.history(20)[1]["message"].asString(), "signature")));
    }

    void failingHealthCheckRollsBackAutomatically()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.publish("2.0.0", v2);

        std::string err;

        {
            TestEngine engine(fixture.config({ CMAKE_COMMAND_PATH, "-E", "true" }));

            REQUIRE(engine.start(&err));
            fixture.setPolicy(1, "1.0.0");
            REQUIRE(runUntilIdle(engine));
            UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        }

        TestEngine engine(fixture.config({ CMAKE_COMMAND_PATH, "-E", "false" }));

        REQUIRE(engine.start(&err));
        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("one"));

        bool sawHealth = false;

        for (const auto& v : engine.history(50))
        {
            sawHealth |= ::updraft::base::Text::contains(v["message"].asString(), "health check");
        }

        REQUIRE(sawHealth);
    }

    // A health check that cannot even start is a failed check (rolled back), not a job that waits forever.
    void healthCheckThatCannotStartRollsBack()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why));

        {
            TestEngine engine(fixture.config());

            REQUIRE(engine.start(&err));
            fixture.setPolicy(1, "1.0.0");
            REQUIRE(runUntilIdle(engine));
        }

        TestEngine engine(fixture.config({ fixture.root + "/no-such-health-check" }));

        REQUIRE(engine.start(&err));
        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));

        bool sawReason = false;

        for (const auto& v : engine.history(50))
        {
            sawReason |=
                ::updraft::base::Text::contains(v["message"].asString(), "health check failed (could not start)");
        }

        REQUIRE(sawReason);
    }

    void deltaUpdateDownloadsOnlyTheDifference()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;
        std::string big(300'000, '\0');

        ::updraft::test::Random rng(5);
        for (char& c : big)
        {
            c = char(rng.bounded(256u));
        }

        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" }, { "big.bin", big } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" }, { "big.bin", big } }, &why);
        const auto v3 = fixture.makePackage("3.0.0", { { "app.txt", "three" }, { "big.bin", big } }, &why);

        fixture.publish("1.0.0", v1);
        REQUIRE(
            pkg::Delta::make(std::string(v1.path), std::string(v2.path), std::string(fixture.root + "/d12.udelta"), 5)
                .ok());
        REQUIRE(fixture.publishWithDelta("2.0.0", v2, "1.0.0", fixture.root + "/d12.udelta"));
        REQUIRE(
            pkg::Delta::make(std::string(v2.path), std::string(v3.path), std::string(fixture.root + "/d23.udelta"), 5)
                .ok());

        // 3.0.0's delta is served damaged: the hash check must reject it and the agent must fall back to the full
        // package
        REQUIRE(fixture.publishWithDelta("3.0.0", v3, "2.0.0", fixture.root + "/d23.udelta",
                                         std::string(readAll(fixture.root + "/d23.udelta")).replace(30, 4, "ZZZZ")));

        TestEngine engine(fixture.config());

        REQUIRE(engine.start(&err));
        fixture.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));

        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("two"));
        UPDRAFT_COMPARE(fixture.gh.requestsMatching("/dl/" + std::to_string(fixture.pkgAssetId["2.0.0"])).size(),
                        0); // full package never fetched
        UPDRAFT_COMPARE(fixture.gh.requestsMatching("/dl/" + std::to_string(fixture.deltaAssetId["2.0.0"])).size() > 0,
                        true);
        UPDRAFT_COMPARE(::updraft::base::Crypto::sha256Hex(
                            readAll(fixture.state + "/cache/acme-app-2.0.0-" + Fixture::host() + ".upkg")),
                        v2.sha); // rebuilt byte-for-byte

        fixture.setPolicy(3, "3.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("3.0.0"));
        UPDRAFT_COMPARE(readAll(fixture.instDir() + "/bin/app.txt"), std::string("three"));
        REQUIRE(fixture.gh.requestsMatching("/dl/" + std::to_string(fixture.pkgAssetId["3.0.0"])).size() >
                0); // fell back to the full package
    }

    void deltaIsSkippedWhenTheBasePackageIsNotCached()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;
        std::string big(100'000, '\0');

        ::updraft::test::Random rng(6);
        for (char& c : big)
        {
            c = char(rng.bounded(256u));
        }

        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" }, { "big.bin", big } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "app.txt", "two" }, { "big.bin", big } }, &why);

        fixture.publish("1.0.0", v1);
        REQUIRE(pkg::Delta::make(std::string(v1.path), std::string(v2.path), std::string(fixture.root + "/d.udelta"), 5)
                    .ok());
        REQUIRE(fixture.publishWithDelta("2.0.0", v2, "1.0.0", fixture.root + "/d.udelta"));

        TestEngine engine(fixture.config());

        REQUIRE(engine.start(&err));
        fixture.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        ::updraft::test::Dir(fixture.state + "/cache")
            .removeRecursively(); // e.g. cleaned by the user: no base to apply the delta to
        ::updraft::test::Dir().mkpath(fixture.state + "/cache");
        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(fixture.gh.requestsMatching("/dl/" + std::to_string(fixture.deltaAssetId["2.0.0"])).size(), 0);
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
            TestEngine engine(w.cfg);

            if (!engine.start(&err))
            {
                return false;
            }

            w.f.setPolicy(1, "1.0.0");

            if (!runUntilIdle(engine) || w.f.installed(engine.db()) != "1.0.0")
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
        TestEngine engine(w.cfg);

        const auto hook = [&](const std::string& p)
        {
            ::updraft::test::ListOps::append(*restarts, { p });
        };

        engine.setRestartHook(hook);
        REQUIRE(engine.start(&err));
        w.f.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(*restarts, std::vector<std::string>{ "acme-app" });
        UPDRAFT_COMPARE(f_installed(w, engine), std::string("1.0.0")); // not recorded until the helper is done
        UPDRAFT_COMPARE(engine.db().jobsInState("handedoff").size(), std::ptrdiff_t(1));
        REQUIRE(::updraft::test::FileInfo::exists(
            selfswap::SwapDir(w.swapDir).helperCopy())); // the helper runs from the state dir
    }

    static std::string f_installed(SelfWorld& w, AgentEngine& a) { return w.f.installed(a.db()); }

public:
    void selfUpdateIsHandedOffAndConfirmedByTheNewAgent()
    {
        SelfWorld world;

        REQUIRE(selfWorld(world, 30000));

        std::vector<std::string> restarts;

        handOff(world, &restarts);
        UPDRAFT_TRY_COMPARE(swapPhase(world.swapDir), std::string("starting"), 30000);
        UPDRAFT_COMPARE(readAll(world.f.instDir() + "/bin/app.txt"),
                        std::string("two")); // installed, not yet committed

        // the service manager starts the new binary: it holds, confirms after selfConfirmMs, the helper commits
        std::string err;
        TestEngine engine(world.cfg);
        EventSpy confirmed(engine);

        REQUIRE(engine.start(&err));
        engine.checkNow(); // not while it holds, but as soon as the update is settled

        const auto sawCheck = [&confirmed]
        {
            const auto hasName = [](const auto& e)
            {
                return e.name == "checkStarted";
            };

            return std::ranges::any_of(confirmed, hasName);
        };

        REQUIRE(!sawCheck());
        UPDRAFT_TRY(!::updraft::test::FileInfo::exists(world.swapDir), 30000);
        UPDRAFT_TRY(sawCheck(), 10000);
        UPDRAFT_COMPARE(world.f.installed(engine.db()), std::string("2.0.0"));
        UPDRAFT_COMPARE(readAll(world.f.instDir() + "/bin/app.txt"), std::string("two"));

        bool sawConfirm = false;

        for (const auto& e : confirmed)
        {
            sawConfirm |= e.name == "selfUpdateConfirmed";
        }

        REQUIRE(sawConfirm);
        UPDRAFT_COMPARE(engine.db().jobsInState("handedoff").size(), std::ptrdiff_t(0));
        REQUIRE(!engine.db().jobsInState("succeeded").empty());
        REQUIRE(runUntilIdle(engine)); // and it works normally again
        UPDRAFT_COMPARE(world.f.installed(engine.db()), std::string("2.0.0"));
    }

    // As on a Mac where its libraries were missing: the agent must stay up, not end for a helper that never starts.
    void anUpdateHelperThatDoesNotRunEndsNothing()
    {
        SelfWorld world;

        REQUIRE(selfWorld(world, 30000));

        const std::string broken = world.cfg.stateDir + "-helper";

        REQUIRE(base::Fs::writeFileAtomic(broken, "not a program"));

        for (const std::string& helper : { std::string(CMAKE_COMMAND_PATH "-is-not-there"), broken })
        {
            world.cfg.swapHelper = helper;

            std::string err;
            std::vector<std::string> restarts;
            TestEngine engine(world.cfg);

            const auto hook = [&](const std::string& p)
            {
                restarts.push_back(p);
            };

            engine.setRestartHook(hook);
            REQUIRE(engine.start(&err));
            world.f.setPolicy(2, "2.0.0");
            REQUIRE(runUntilIdle(engine));
            REQUIRE(restarts.empty());
            UPDRAFT_COMPARE(world.f.installed(engine.db()), std::string("1.0.0"));
            REQUIRE(engine.db().jobsInState("handedoff").empty());
            REQUIRE(!::updraft::test::FileInfo::exists(world.swapDir));
        }
    }

    void selfUpdateThatIsNeverConfirmedIsRolledBackByTheHelper()
    {
        SelfWorld world;

        REQUIRE(selfWorld(world, 1500));

        std::vector<std::string> restarts;

        handOff(world, &restarts);

        // the new agent never comes up: the helper times out and puts 1.0.0 back on its own
        UPDRAFT_TRY_COMPARE(swapPhase(world.swapDir), std::string("rolledBack"), 30000);
        UPDRAFT_COMPARE(readAll(world.f.instDir() + "/bin/app.txt"), std::string("one"));

        std::string err;
        TestEngine engine(world.cfg);

        REQUIRE(engine.start(&err)); // the old agent records the outcome
        REQUIRE(!::updraft::test::FileInfo::exists(world.swapDir));
        UPDRAFT_COMPARE(world.f.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(engine.db().setting("self.bad.acme-app"), std::string("2.0.0"));
        UPDRAFT_COMPARE(engine.db().jobsInState("rolledback").size(), std::ptrdiff_t(1));
        REQUIRE(runUntilIdle(engine)); // policy still says 2.0.0: not retried on its own
        UPDRAFT_COMPARE(world.f.installed(engine.db()), std::string("1.0.0"));
        REQUIRE(!::updraft::test::FileInfo::exists(world.swapDir));
    }

#ifndef _WIN32
    void helperThatDiedIsResumedByTheNextAgent()
    {
        SelfWorld world;

        REQUIRE(selfWorld(world, 30000));

        std::vector<std::string> restarts;

        handOff(world, &restarts);
        UPDRAFT_TRY_COMPARE(swapPhase(world.swapDir), std::string("starting"), 30000);

        const std::int64_t pid = selfswap::SwapDir(world.swapDir).readState()->helperPid;

        REQUIRE(pid > 0);
        ::kill(pid_t(pid), SIGKILL); // the helper dies while it waits
        UPDRAFT_TRY(!base::Process::isAlive(pid), 5000);

        std::string err;
        TestEngine engine(world.cfg); // the new agent finds it dead, restarts it, confirms

        REQUIRE(engine.start(&err));
        UPDRAFT_TRY(!::updraft::test::FileInfo::exists(world.swapDir), 30000);
        UPDRAFT_COMPARE(world.f.installed(engine.db()), std::string("2.0.0"));
    }
#endif

    void serviceUnitsLetTheHelperOutliveTheAgent()
    {
        ServiceSpec spec
        {
            "/opt/updraft/bin/updraftd",
            "/etc/updraft/agent.json",
            Scope::System,
            {}
        };

        REQUIRE(::updraft::base::Text::contains(serviceOf(::updraft::base::Os::Linux)->definition(spec),
                                                "\nKillMode=process\n"));

        const std::string plist = serviceOf(::updraft::base::Os::MacOS)->definition(spec);

        UPDRAFT_COMPARE(plistValue(plist, "AbandonProcessGroup"), std::string("<true"));
        REQUIRE(!ServiceManager::here()->restart(Scope::System).empty());

        // an explicit umask, so installed software stays readable whatever started the service
        REQUIRE(
            ::updraft::base::Text::contains(serviceOf(::updraft::base::Os::Linux)->definition(spec), "\nUMask=0022\n"));
        UPDRAFT_COMPARE(plistValue(plist, "Umask"), std::string("<integer 18"));
    }

    // Something in the way of the desktop socket: the agent runs all the same, says so, and has it later.

    void anAgentStartsWithoutItsDesktopSocket()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        AgentConfig cfg = fixture.config();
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
        Fixture fixture;

        REQUIRE(fixture.init());

        AgentConfig cfg = fixture.config();
        TestService svc(cfg);

        const auto peerLookup = [&](std::intptr_t h)
        {
            Peer peer = stranger;
            peer.user = Peer::of(h).user;

            return peer;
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
        AgentConfig cfg2 = fixture.config();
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
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
        fixture.setPolicy(1, "2.0.0", "1.0.0", { "1.0.0" });

        TestEngine engine(fixture.config());

        REQUIRE(engine.start(&err));
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        REQUIRE(!engine.install("acme-app", "1.0.0", &err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "recalled"), err.c_str());
        REQUIRE(!engine.rollback("acme-app", "1.0.0", &err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "recalled"), err.c_str());
        REQUIRE(!engine.rollback("acme-app", "3.0.0", &err)); // "rollback" to a newer version
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "not older"), err.c_str());
    }

    void manualDowngradeNeedsThePublishersConsent()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.allowDowngrade = true;
        fixture.publish("1.5.0", fixture.makePackage("1.5.0", { { "app.txt", "one and a half" } }, &why));
        fixture.allowDowngrade = false;
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why));
        fixture.setPolicy(1, "2.0.0");

        TestEngine engine(fixture.config());

        REQUIRE(engine.start(&err));
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));

        EventSpy done(engine);

        REQUIRE(engine.rollback("acme-app", "1.0.0", &err)); // accepted, then refused by 1.0.0's manifest
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        REQUIRE(!engine.db().jobsInState("failed").empty());
        REQUIRE(engine.install("acme-app", "1.5.0", &err)); // published with --allow-downgrade
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.5.0"));
    }

    void undoingARecentUpdateNeedsNoConsent()
    {
        UndoSetup setup;

        undoSetup(setup, false);
        REQUIRE(setup.ok);

        AgentEngine& engine = *setup.engine;

        REQUIRE(engine.rollback("acme-app", "1.0.0", &setup.err)); // 1.0.0 has no downgrade_allowed
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(setup.fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE_MESSAGE(engine.db().jobsInState("failed").empty(), (lastFailure(engine)).c_str());

        // No chain: from 1.0.0 the "previous" is now 2.0.0, so 0.9.0 still needs its own consent.
        REQUIRE(engine.rollback("acme-app", "0.9.0", &setup.err));
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(setup.fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(lastFailure(engine), "not the version installed before"),
                        (lastFailure(engine)).c_str());
    }

    void undoRefusedWhenTheReleaseSaysNoUndo()
    {
        UndoSetup setup;

        undoSetup(setup, true);
        REQUIRE(setup.ok);
        REQUIRE(setup.engine->rollback("acme-app", "1.0.0", &setup.err));
        UPDRAFT_TRY(!setup.engine->busy(), 30000);
        UPDRAFT_COMPARE(setup.fixture.installed(setup.engine->db()), std::string("2.0.0"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(lastFailure(*setup.engine), "--no-undo"),
                        (lastFailure(*setup.engine)).c_str());
    }

    void undoRefusedAfterTheWindowOrWhenTurnedOff()
    {
        {
            UndoSetup setup;

            undoSetup(setup, false);
            REQUIRE(setup.ok);

            // pretend 2.0.0 went in four days ago
            REQUIRE(setup.engine->db().connection().execute(
                "UPDATE jobs SET finished = ? WHERE to_ver = '2.0.0'",
                {
                    ::updraft::test::DateTime::currentDateTimeUtc().addDays(-4).toString(
                      ::updraft::test::DateTime::ISODateWithMs)
                }));
            REQUIRE(setup.engine->rollback("acme-app", "1.0.0", &setup.err));
            UPDRAFT_TRY(!setup.engine->busy(), 30000);
            UPDRAFT_COMPARE(setup.fixture.installed(setup.engine->db()), std::string("2.0.0"));
            REQUIRE_MESSAGE(::updraft::base::Text::contains(lastFailure(*setup.engine), "hours ago"),
                            (lastFailure(*setup.engine)).c_str());
        }

        {
            UndoSetup setup;

            undoSetup(setup, false, 0);
            REQUIRE(setup.ok);
            REQUIRE(setup.engine->rollback("acme-app", "1.0.0", &setup.err));
            UPDRAFT_TRY(!setup.engine->busy(), 30000);
            UPDRAFT_COMPARE(setup.fixture.installed(setup.engine->db()), std::string("2.0.0"));
            REQUIRE_MESSAGE(::updraft::base::Text::contains(lastFailure(*setup.engine), "turned off"),
                            (lastFailure(*setup.engine)).c_str());
        }
    }

    void undoToARecalledVersionIsStillRefused()
    {
        UndoSetup setup;

        undoSetup(setup, false);
        REQUIRE(setup.ok);
        setup.fixture.setPolicy(2, "2.0.0", {}, { "1.0.0" }); // 1.0.0 recalled
        setup.engine->checkNow();
        REQUIRE(runUntilIdle(*setup.engine));
        REQUIRE(!setup.engine->rollback("acme-app", "1.0.0", &setup.err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(setup.err, "recalled"), setup.err.c_str());
    }

    void cachePruningLeavesOtherProductsAlone()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        std::string err;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "app.txt", "two" } }, &why));

        AgentConfig cfg = fixture.config();
        cfg.keepPackages = 1;
        TestEngine engine(cfg);

        REQUIRE(engine.start(&err));

        const std::string other = cfg.stateDir + "/cache/acme-app-helper-1.0.0-" + cfg.platform + ".upkg";

        REQUIRE(updraft::test::writeFile(other, "another product's offline-rollback package"));
        fixture.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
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
        Fixture fixture;

        REQUIRE(fixture.init());

        AgentConfig cfg = fixture.config();

        REQUIRE(::updraft::test::File::link(fine, cfg.stateDir + "-link"));
        cfg.stateDir += "-link";

        TestEngine engine(cfg);
        std::string err;

        REQUIRE(!engine.start(&err));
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
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "a.txt", "1" }, { "b.txt", "2" }, { "c.txt", "3" } }, &why);

        REQUIRE(!v1.pkg.empty());
        ::updraft::test::Dir().mkpath(fixture.state);

        int jobId = 0;

        {
            // a previous daemon died ("power loss") in the middle of an install
            StateDb db;

            REQUIRE(db.open((fixture.state + "/updraft.db")));
            jobId = db.createJob("acme-app", "install", "", "1.0.0");

            uds::CompileOptions co;
            co.target = *uds::Target::parse(Fixture::host());
            co.payloadDir = fixture.root + "/payload-1.0.0";
            const auto compiled = uds::compileSource(
                "t",
                std::string(
                    "Product \"acme-app\"\nName \"A\"\nVersion \"1.0.0\"\nInstallDir \"$HOME/acme\"\nSection \"s\" S /required\n  SetOutPath \"$INSTDIR\"\n  File /r \"bin\"\nSectionEnd\n"),
                co);

            REQUIRE(compiled.ok());

            uds::StateJournalSink sink(&db, jobId);
            uds::RunOptions options;
            options.system = uds::SystemContext::sandbox((fixture.root + "/sys"));
            options.system.home = (fixture.root + "/home");
            options.payloadDir = co.payloadDir;
            options.journalSink = &sink;
            options.backupDir = uds::Journal::backupDirFor(fixture.state, jobId);
            options.fault.crashAtOp = 1;
            const auto result = uds::Interpreter::run(*compiled.program, options);

            REQUIRE(result.crashed);
            REQUIRE(::updraft::test::FileInfo::exists(fixture.instDir())); // partial install is on disk
        }

        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE_MESSAGE(engine.start(&err), err.c_str()); // start() repairs interrupted jobs
        UPDRAFT_COMPARE(engine.db().job(jobId)->state, std::string("rolledback"));
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(fixture.instDir() + "/bin/a.txt"),
                        "the partial install must be undone");
    }

    void ipcDrivesTheEngine()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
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

    static std::unique_ptr<ServiceManager> serviceOf(::updraft::base::Os os)
    {
        return ServiceManager::forSystem(os, { "/home/a", 501 });
    }

    // Each system's commands are worked out here, on any system.
    void eachSystemKeepsTheServiceInItsOwnWay()
    {
        using ::updraft::base::Os;
        using Command = ServiceManager::Command;

        const auto mac = serviceOf(Os::MacOS);
        const auto linux_ = serviceOf(Os::Linux);
        const auto haiku = serviceOf(Os::Haiku);
        const auto windows = serviceOf(Os::Windows);
        const std::string agents = "/home/a/Library/LaunchAgents/com.updraft.agent.user.plist";

        UPDRAFT_COMPARE(mac->file(Scope::System), std::string("/Library/LaunchDaemons/com.updraft.agent.plist"));
        UPDRAFT_COMPARE(mac->file(Scope::User), agents);
        UPDRAFT_COMPARE(mac->log(Scope::System), std::string("/var/log/updraftd.log"));
        REQUIRE((mac->start(Scope::User) == Command{ "/bin/launchctl", "bootstrap", "gui/501", agents }));
        REQUIRE((mac->restart(Scope::System) ==
                 Command{ "/bin/launchctl", "kickstart", "-k", "system/com.updraft.agent" }));
        REQUIRE((mac->stop(Scope::User) == Command{ "/bin/launchctl", "bootout", "gui/501/com.updraft.agent.user" }));

        UPDRAFT_COMPARE(linux_->file(Scope::System), std::string("/etc/systemd/system/updraftd.service"));
        UPDRAFT_COMPARE(linux_->file(Scope::User), std::string("/home/a/.config/systemd/user/updraftd.service"));
        REQUIRE((linux_->start(Scope::System) == Command{ "systemctl", "enable", "--now", "updraftd.service" }));
        REQUIRE((linux_->restart(Scope::User) == Command{ "systemctl", "--user", "restart", "updraftd.service" }));
        REQUIRE((linux_->stop(Scope::System) == Command{ "systemctl", "disable", "--now", "updraftd.service" }));
        REQUIRE(linux_->stopForUpdate(Scope::System).empty());

        UPDRAFT_COMPARE(haiku->file(Scope::System), std::string("/boot/system/settings/launch/updraft"));
        UPDRAFT_COMPARE(haiku->file(Scope::User), std::string("/home/a/config/settings/launch/updraft"));
        REQUIRE((haiku->start(Scope::User).empty() && haiku->stop(Scope::User).empty()));
        REQUIRE((haiku->restart(Scope::User) == Command{ "/bin/launch_roster", "restart", "x-vnd.updraft-agent" }));

        REQUIRE(windows->file(Scope::System).empty());
        REQUIRE((windows->restart(Scope::System) == Command{ "sc.exe", "start", "UpdraftAgent" }));
        REQUIRE((windows->stopForUpdate(Scope::System) == Command{ "net.exe", "stop", "UpdraftAgent" }));
    }

    void serviceDefinitionsAreWellFormed()
    {
        ServiceSpec spec;
        spec.exePath = "/opt/Up & Draft/updraftd";
        spec.configPath = "/etc/updraft/agent.json";
        const std::string plist = serviceOf(::updraft::base::Os::MacOS)->definition(spec);

        REQUIRE(::updraft::base::Text::contains(plist, "<string>com.updraft.agent</string>"));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(plist, "Up &amp; Draft"), "paths must be XML-escaped");
        REQUIRE(::updraft::base::Text::contains(plist, "<key>KeepAlive</key>"));

        const std::string unit = serviceOf(::updraft::base::Os::Linux)->definition(spec);

        REQUIRE(::updraft::base::Text::contains(
            unit, "ExecStart=\"/opt/Up & Draft/updraftd\" --foreground --config /etc/updraft/agent.json"));
        REQUIRE(::updraft::base::Text::contains(unit, "WantedBy=multi-user.target"));
        spec.scope = Scope::User;
        REQUIRE(::updraft::base::Text::contains(serviceOf(::updraft::base::Os::Linux)->definition(spec),
                                                "WantedBy=default.target"));
        REQUIRE(::updraft::base::Text::contains(serviceOf(::updraft::base::Os::MacOS)->definition(spec),
                                                "com.updraft.agent.user"));
        REQUIRE(
            ::updraft::base::Text::contains(serviceOf(::updraft::base::Os::Windows)->definition(spec), "--service"));

        // Haiku's launch_daemon: quotes and backslashes are escaped, and a word it would put a folder in for is refused
        spec.configPath = "/boot/home/a \"b\\c";
        UPDRAFT_COMPARE(
            serviceOf(::updraft::base::Os::Haiku)->definition(spec),
            std::string(
                "service x-vnd.updraft-agent {\n\tlaunch \"/bin/env\" \"HOME=/boot/home\" \"/opt/Up & Draft/updraftd\" \"--foreground\" \"--config\" \"/boot/home/a \\\"b\\\\c\"\n}\n"));

        for (const char* bad : { "/a/$HOME/b", "/a\nservice x {" })
        {
            spec.configPath = bad;
            UPDRAFT_COMPARE(serviceOf(::updraft::base::Os::Haiku)->definition(spec), std::string());
        }
    }

    // install_mode "ask": download and verify, then wait; approve installs from the cache, skip never offers that
    // version again, the policy's force_after_hours ends the wait, and recalls are never held.
    void askModeWaitsForApproval()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "a", "1" } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "a", "2" } }, &why);
        const auto v3 = fixture.makePackage("3.0.0", { { "a", "3" } }, &why);

        fixture.notes = "## What's new\n\n- Faster *sync*\n- [Changelog](https://example.com/changes)";
        fixture.publish("1.0.0", v1);
        fixture.notes.clear();
        fixture.publish("2.0.0", v2);
        fixture.publish("3.0.0", v3);

        AgentConfig cfg = fixture.config();
        cfg.installMode = "ask";
        TestEngine engine(cfg);
        std::string err;

        REQUIRE(engine.start(&err));

        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));

        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        engine.setClock(clock);

        EventSpy events(engine);

        fixture.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        REQUIRE_MESSAGE(fixture.installed(engine.db()).empty(), "ask mode must not install on its own");

        ::updraft::base::Json p = engine.products()[0];

        UPDRAFT_COMPARE(p["installMode"].asString(), std::string("ask"));
        UPDRAFT_COMPARE(p["state"].asString(), std::string("awaiting-approval"));
        UPDRAFT_COMPARE(p["pending"]["version"].asString(), std::string("1.0.0"));
        REQUIRE(::updraft::base::Text::contains(p["pending"]["notes"].asString(), "Faster *sync*"));
        REQUIRE(
            ::updraft::test::FileInfo::exists(fixture.state + "/cache/acme-app-1.0.0-" + Fixture::host() + ".upkg"));

        bool told = false;

        for (const auto& a : events)
        {
            if (a.name == "approvalNeeded")
            {
                told = a.params["notify"].asBool();
            }
        }

        REQUIRE(told);
        UPDRAFT_COMPARE(engine.db().recentJobs(1).at(0).state, std::string("awaiting-approval"));

        // another check: still waiting, nothing downloaded again
        const std::string dl1 = "/dl/" + std::to_string(fixture.pkgAssetId["1.0.0"]);
        const int before = fixture.gh.requestsMatching(dl1).size();

        REQUIRE(runUntilIdle(engine));
        REQUIRE(fixture.installed(engine.db()).empty());
        UPDRAFT_COMPARE(fixture.gh.requestsMatching(dl1).size(), before);

        // "tonight" needs a maintenance window
        REQUIRE(!engine.approve("acme-app", "1.0.0", "window", &err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "no maintenance window"), err.c_str());
        REQUIRE(!engine.approve("acme-app", "9.9.9", "now", &err));
        REQUIRE(engine.approve("acme-app", "1.0.0", "now", &err));
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(fixture.gh.requestsMatching(dl1).size(), before); // installed from the verified download
        REQUIRE(!engine.products()[0].contains("pending"));

        // skip: 2.0.0 is never offered again
        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(engine.products()[0]["pending"]["version"].asString(), std::string("2.0.0"));
        REQUIRE(engine.skip("acme-app", "2.0.0", &err));
        REQUIRE(runUntilIdle(engine));
        p = engine.products()[0];
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE(!p.contains("pending"));
        UPDRAFT_COMPARE(p["skipped"].asString(), std::string("2.0.0"));

        // a security fix: waits at most 24 hours
        fixture.forceAfterHours = 24;
        fixture.setPolicy(3, "3.0.0");
        REQUIRE(runUntilIdle(engine));
        p = engine.products()[0];
        UPDRAFT_COMPARE(p["pending"]["version"].asString(), std::string("3.0.0"));
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(p["pending"]["forceAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate),
                        now.addSecs(24 * 3600));
        now = now.addSecs(23 * 3600);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        now = now.addSecs(2 * 3600);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("3.0.0"));
        REQUIRE(!engine.products()[0].contains("pending"));

        // a recall moves the machine back without asking
        fixture.forceAfterHours = -1;
        fixture.setPolicy(4, "1.0.0", {}, { "3.0.0" });
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
    }

    void approvedForTonightWaitsForTheWindow()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "a", "1" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.installMode = "download-only";
        cfg.maintenanceWindow = *MaintenanceWindow::fromJson(::updraft::test::JsonOps::parse(kRaw0()), nullptr);
        TestEngine engine(cfg);
        std::string err;

        REQUIRE(engine.start(&err));

        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));

        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        engine.setClock(clock);

        EventSpy events(engine);

        REQUIRE(runUntilIdle(
            engine)); // noon, outside the window: downloads and waits anyway (only installing waits for it)

        bool told = true;

        for (const auto& a : events)
        {
            if (a.name == "approvalNeeded")
            {
                told = a.params["notify"].asBool();
            }
        }

        REQUIRE_MESSAGE(!told, "download-only tells nobody");
        UPDRAFT_COMPARE(engine.products()[0]["pending"]["version"].asString(), std::string("1.0.0"));
        REQUIRE(
            ::updraft::test::FileInfo::exists(fixture.state + "/cache/acme-app-1.0.0-" + Fixture::host() + ".upkg"));
        REQUIRE(engine.approve("acme-app", {}, "window", &err));
        REQUIRE(runUntilIdle(engine)); // noon: outside the window
        REQUIRE(fixture.installed(engine.db()).empty());
        UPDRAFT_COMPARE(engine.products()[0]["pending"]["when"].asString(), std::string("window"));
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 17), ::updraft::test::Time(2, 30));
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
    }

    static ::updraft::base::Json pendingOf(AgentEngine& e) { return e.products()[0]["pending"]; }

    static std::string cachePkg(const Fixture& f, const std::string& v)
    {
        return f.state + "/cache/acme-app-" + v + "-" + Fixture::host() + ".upkg";
    }

    void autoModeDownloadsOutsideTheWindowAndInstallsInIt()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "a", "1" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.maintenanceWindow = *MaintenanceWindow::fromJson(::updraft::test::JsonOps::parse(kRaw0()), nullptr);
        TestEngine engine(cfg);
        std::string err;

        REQUIRE(engine.start(&err));

        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));

        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        engine.setClock(clock);

        EventSpy events(engine);

        REQUIRE(runUntilIdle(engine));
        REQUIRE_MESSAGE(::updraft::test::FileInfo::exists(cachePkg(fixture, "1.0.0")),
                        "downloaded at noon, outside the window");
        REQUIRE(fixture.installed(engine.db()).empty());
        UPDRAFT_COMPARE(pendingOf(engine)["reason"].asString(), std::string("window"));
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(pendingOf(engine)["installAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 17), ::updraft::test::Time(2, 0)));
        UPDRAFT_COMPARE(engine.db().product("acme-app")->state, std::string("ready"));

        bool asked = false;
        bool ready = false;

        for (const auto& a : events)
        {
            asked |= a.name == "approvalNeeded";
            ready |= a.name == "updateReady";
        }

        REQUIRE_MESSAGE((!asked && ready), "nobody is asked anything: the update is simply ready");
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 17), ::updraft::test::Time(2, 5));
        engine.reevaluate(); // what the due timer does
        UPDRAFT_TRY(!engine.busy() && fixture.installed(engine.db()) == "1.0.0", 30000);
        REQUIRE((pendingOf(engine).size() == 0));
    }

    void thePublishersInstallAtIsAFloorForEverybody()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "a", "1" } }, &why));
        fixture.channelExtra = R"(,"install_at":"2026-12-20T02:00")"; // no offset: this machine's local time
        fixture.policyFormat = 2;
        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE(engine.start(&err));

        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));

        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        engine.setClock(clock);
        REQUIRE(runUntilIdle(engine));
        REQUIRE(::updraft::test::FileInfo::exists(cachePkg(fixture, "1.0.0")));
        REQUIRE(fixture.installed(engine.db()).empty());
        UPDRAFT_COMPARE(pendingOf(engine)["reason"].asString(), std::string("scheduled"));
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(pendingOf(engine)["installAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 20), ::updraft::test::Time(2, 0)));

        // a time the user chose that is earlier than the publisher's date does not win
        REQUIRE(engine.approve("acme-app", {}, "2026-12-17T03:00", &err));
        ::updraft::test::Wait::wait(200);
        REQUIRE(fixture.installed(engine.db()).empty());
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 18), ::updraft::test::Time(3, 0));
        engine.reevaluate();
        ::updraft::test::Wait::wait(200);
        REQUIRE(fixture.installed(engine.db()).empty());

        // the machine slept through the date: it installs on waking, not never
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 24), ::updraft::test::Time(9, 0));
        engine.reevaluate();
        UPDRAFT_TRY(!engine.busy() && fixture.installed(engine.db()) == "1.0.0", 30000);
    }

    void aHostGroupScheduleAndTheAdminsSlotGateInstalls()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "a", "1" } }, &why));
        fixture.productExtra = R"("schedules":{"host-group:lab":{"days":["sat"],"at":"03:00","duration_minutes":60}})";
        fixture.policyFormat = 2;
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.hostGroups = { "lab" };
        TestEngine engine(cfg);
        std::string err;

        REQUIRE(engine.start(&err));

        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0)); // a Wednesday

        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        engine.setClock(clock);
        REQUIRE(runUntilIdle(engine));
        REQUIRE(fixture.installed(engine.db()).empty());
        UPDRAFT_COMPARE(pendingOf(engine)["reason"].asString(), std::string("scheduled"));
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(pendingOf(engine)["installAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 19), ::updraft::test::Time(3, 0)));
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 19), ::updraft::test::Time(3, 20));
        engine.reevaluate();
        UPDRAFT_TRY(!engine.busy() && fixture.installed(engine.db()) == "1.0.0", 30000);

        // the admin's own slot: Sundays 04:00, used instead of a maintenance window
        Fixture otherFixture;

        REQUIRE(otherFixture.init());
        otherFixture.publish("1.0.0", otherFixture.makePackage("1.0.0", { { "a", "1" } }, &why));
        otherFixture.setPolicy(1, "1.0.0");

        AgentConfig c2 = otherFixture.config();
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
        REQUIRE(otherFixture.installed(e2.db()).empty());
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(pendingOf(e2)["installAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 20), ::updraft::test::Time(4, 0)));
        now2 = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 20), ::updraft::test::Time(4, 10));
        e2.reevaluate();
        UPDRAFT_TRY(!e2.busy() && otherFixture.installed(e2.db()) == "1.0.0", 30000);
    }

    void aUserChosenTimeInstallsThere()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "a", "1" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.installMode = "ask";
        TestEngine engine(cfg);
        std::string err;

        REQUIRE(engine.start(&err));

        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));

        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        engine.setClock(clock);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(pendingOf(engine)["reason"].asString(), std::string("approval"));
        REQUIRE(!engine.approve("acme-app", {}, "next tuesday", &err));
        REQUIRE(engine.approve("acme-app", {}, "2026-12-16T23:30", &err));
        ::updraft::test::Wait::wait(200);
        REQUIRE(fixture.installed(engine.db()).empty());
        UPDRAFT_COMPARE(pendingOf(engine)["reason"].asString(), std::string("scheduled"));
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(23, 31));
        engine.reevaluate();
        UPDRAFT_TRY(!engine.busy() && fixture.installed(engine.db()) == "1.0.0", 30000);
    }

    void theForceClockStartsWhenThePublishersDatePasses()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "a", "1" } }, &why));
        fixture.forceAfterHours = 1;
        fixture.channelExtra = R"(,"install_at":"2026-12-20T02:00:00Z")";
        fixture.policyFormat = 2;
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.installMode = "ask";
        TestEngine engine(cfg);
        std::string err;

        REQUIRE(engine.start(&err));

        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));

        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        engine.setClock(clock);
        REQUIRE(runUntilIdle(engine));

        // held since Dec 16, but the hour starts at the publisher's date, not when it was downloaded
        UPDRAFT_COMPARE(::updraft::test::DateTime::fromString(pendingOf(engine)["forceAt"].asString(),
                                                              ::updraft::test::DateTime::ISODate)
                            .toUTC(),
                        ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 20), ::updraft::test::Time(3, 0),
                                                  ::updraft::test::DateTime::UTC));
        now = ::updraft::test::DateTime::fromString("2026-12-20T02:30:00Z", ::updraft::test::DateTime::ISODate);
        engine.reevaluate();
        ::updraft::test::Wait::wait(300);
        REQUIRE_MESSAGE(fixture.installed(engine.db()).empty(), "the date has passed but not the hour after it");
        now = ::updraft::test::DateTime::fromString("2026-12-20T03:30:00Z", ::updraft::test::DateTime::ISODate);
        engine.reevaluate();
        UPDRAFT_TRY(!engine.busy() && fixture.installed(engine.db()) == "1.0.0", 30000);
    }

    void aPreDownloadCannotBeApprovedAsIfItWereAnUpdate()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "a", "1" } }, &why));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "a", "2" } }, &why));
        fixture.channelExtra = R"(,"next":"2.0.0")";
        fixture.policyFormat = 2;
        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE(engine.start(&err));
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(pendingOf(engine)["reason"].asString(), std::string("next"));
        REQUIRE(!engine.approve("acme-app", {}, "now", &err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "agent install"), err.c_str());
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
    }

    void predownloadFetchesTheTargetBeforeTheRolloutReachesThisMachine()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "a", "1" } }, &why));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "a", "2" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE(engine.start(&err));
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));

        // 2.0.0 is rolled out to nobody yet, but announced as pre-downloadable
        fixture.rolloutPct = 0;
        fixture.channelExtra = R"(,"predownload":true)";
        fixture.policyFormat = 2;
        fixture.setPolicy(2, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE_MESSAGE(::updraft::test::FileInfo::exists(cachePkg(fixture, "2.0.0")),
                        "downloaded ahead of the rollout");
        UPDRAFT_COMPARE(pendingOf(engine)["version"].asString(), std::string("2.0.0"));
        UPDRAFT_COMPARE(pendingOf(engine)["reason"].asString(), std::string("rollout"));
        REQUIRE_MESSAGE((engine.db().product("acme-app")->state != "awaiting-approval" &&
                         engine.db().product("acme-app")->state != "ready"),
                        "not an update for this machine yet");

        // the rollout widens: it installs without being asked and without fetching again
        ::updraft::test::File::remove(fixture.state + "/cache/.marker");
        fixture.rolloutPct = 100;
        fixture.setPolicy(3, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(!engine.busy() && fixture.installed(engine.db()) == "2.0.0", 30000);
        REQUIRE((pendingOf(engine).size() == 0));
    }

    void anAnnouncedNextVersionIsFetchedAndHeldWithoutTargetingIt()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "a", "1" } }, &why));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "a", "2" } }, &why));
        fixture.channelExtra = R"(,"next":"2.0.0")";
        fixture.policyFormat = 2;
        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE(engine.start(&err));
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE(::updraft::test::FileInfo::exists(cachePkg(fixture, "2.0.0")));
        UPDRAFT_COMPARE(pendingOf(engine)["reason"].asString(), std::string("next"));

        // the day comes: the channel moves to 2.0.0 and it installs from the cache
        fixture.channelExtra.clear();
        fixture.policyFormat = 0;
        fixture.setPolicy(2, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_TRY(!engine.busy() && fixture.installed(engine.db()) == "2.0.0", 30000);
    }

    void aRecallWhileAReleaseIsReadyDropsIt()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "a", "1" } }, &why));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "a", "2" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE(engine.start(&err));

        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));

        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        engine.setClock(clock);
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        fixture.channelExtra = R"(,"install_at":"2026-12-20T02:00")";
        fixture.policyFormat = 2;
        fixture.setPolicy(2, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(pendingOf(engine)["version"].asString(), std::string("2.0.0"));
        UPDRAFT_COMPARE(pendingOf(engine)["reason"].asString(), std::string("scheduled"));
        fixture.setPolicy(3, "1.0.0", {}, { "2.0.0" }); // 2.0.0 is recalled before its date
        REQUIRE(runUntilIdle(engine));
        REQUIRE((pendingOf(engine).size() == 0));
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 21), ::updraft::test::Time(9, 0));
        engine.reevaluate();
        ::updraft::test::Wait::wait(300);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
    }

    void aPolicyFromANewerFormatIsRefusedAndTheOldOneKeepsWorking()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;

        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "a", "1" } }, &why));
        fixture.setPolicy(1, "1.0.0");

        TestEngine engine(fixture.config());
        std::string err;

        REQUIRE(engine.start(&err));
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        fixture.publish("2.0.0", fixture.makePackage("2.0.0", { { "a", "2" } }, &why));
        fixture.policyFormat = 9;
        fixture.setPolicy(2, "2.0.0", "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
    }

    void maintenanceWindowAndMeteredDeferAutomaticWorkOnly()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        std::string why;
        const auto v1 = fixture.makePackage("1.0.0", { { "a", "1" } }, &why);
        const auto v2 = fixture.makePackage("2.0.0", { { "a", "2" } }, &why);

        fixture.publish("1.0.0", v1);
        fixture.publish("2.0.0", v2);
        fixture.setPolicy(1, "1.0.0");

        AgentConfig cfg = fixture.config();
        cfg.maintenanceWindow = *MaintenanceWindow::fromJson(::updraft::test::JsonOps::parse(kRaw0()), nullptr);
        TestEngine engine(cfg);
        std::string err;

        REQUIRE(engine.start(&err));

        ::updraft::test::DateTime now(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(12, 0));

        const auto clock = [&]
        {
            return ::updraft::test::DateTime::toStd(now);
        };

        engine.setClock(clock);

        bool metered = false;

        const auto meteredProbe = [&]
        {
            return metered;
        };

        engine.machine().metered = meteredProbe;

        REQUIRE(runUntilIdle(engine)); // noon: outside the window
        REQUIRE_MESSAGE(fixture.installed(engine.db()).empty(), "automatic install must wait for the window");
        UPDRAFT_COMPARE(engine.status()["deferred"].asString(), std::string("outside the maintenance window"));
        REQUIRE(!engine.products()[0]["target"].asString().empty()); // the GUI still sees what is pending

        // a manual request is never deferred
        REQUIRE(engine.install("acme-app", "1.0.0", &err));
        UPDRAFT_TRY(!engine.busy(), 30000);
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));

        // 03:00 but on a metered link: still held
        fixture.setPolicy(2, "2.0.0");
        now = ::updraft::test::DateTime(::updraft::test::Date(2026, 12, 16), ::updraft::test::Time(3, 0));
        metered = true;
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        UPDRAFT_COMPARE(engine.status()["deferred"].asString(), std::string("metered connection"));

        metered = false;
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
    }

    void windowAndProxyParsing()
    {
        std::string err;
        const auto window = *MaintenanceWindow::fromJson(::updraft::test::JsonOps::parse(kRaw1()), nullptr);

        auto at = [](int y, int m, int d, int h, int mi)
        {
            return ::updraft::test::DateTime::toStd(
                ::updraft::test::DateTime(::updraft::test::Date(y, m, d), ::updraft::test::Time(h, mi)));
        };

        REQUIRE(window.contains(at(2026, 12, 19, 23, 0))); // Saturday 23:00
        REQUIRE(window.contains(at(2026, 12, 20, 3, 59))); // ...still the Saturday-night window on Sunday morning
        REQUIRE(!window.contains(at(2026, 12, 20, 4, 0)));
        REQUIRE(!window.contains(at(2026, 12, 20, 23, 0))); // Sunday night: not a listed day
        REQUIRE(!window.contains(at(2026, 12, 19, 12, 0)));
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
        Fixture fixture;
        std::string why;

        REQUIRE(fixture.init());

        for (const char* v : { "1.0.0", "2.0.0", "3.0.0" })
        {
            fixture.publish(v, fixture.makePackage(v, { { "app.txt", v } }, &why));
        }

        AgentConfig cfg = fixture.config();
        TestEngine engine(cfg);
        std::atomic<int> days{ 0 };

        const auto clock = [&days]
        {
            return base::Time::now() + std::chrono::hours(24 * days.load());
        };

        engine.setClock(clock);

        std::string err;

        REQUIRE(engine.start(&err));

        const auto until = [](int d)
        {
            return "\"expires\":\"" + base::Time::toIso(base::Time::now() + std::chrono::hours(24 * d)) + "\",";
        };

        fixture.topExtra = until(10);
        fixture.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE(engine.status().contains("policyExpires"));

        fixture.topExtra = until(-1); // newer, but already over: the one in force stays
        fixture.setPolicy(2, "2.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        REQUIRE(base::Text::contains(engine.status()["lastCheckError"].asString(), "expired"));
        UPDRAFT_COMPARE(engine.db().currentPolicySerial().value_or(0), std::int64_t(1));

        fixture.topExtra = until(20);
        fixture.setPolicy(3, "2.0.0", "1.0.0", { "3.0.0" });
        days = 30; // held back until it was over
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
        days = 0;
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        REQUIRE(engine.status()["lastCheckError"].asString().empty());
        days = 30; // the stored one runs out: said, and its recalls still hold
        REQUIRE(runUntilIdle(engine));
        REQUIRE(base::Text::contains(engine.status()["lastCheckError"].asString(), "expired"));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        REQUIRE(!engine.install("acme-app", "3.0.0", &err));
        REQUIRE(base::Text::contains(err, "recalled"));
        fixture.topExtra = until(60);
        fixture.setPolicy(4, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
    }

    void aFreshMachineRefusesAnOldPolicy()
    {
        Fixture fixture;
        std::string why;
        std::string err;

        REQUIRE(fixture.init());
        fixture.publish("1.0.0", fixture.makePackage("1.0.0", { { "app.txt", "one" } }, &why));

        AgentConfig cfg = fixture.config();
        cfg.minPolicySerial = 5;
        TestEngine engine(cfg);

        REQUIRE(engine.start(&err));
        fixture.setPolicy(4, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        REQUIRE(fixture.installed(engine.db()).empty());
        REQUIRE(base::Text::contains(engine.status()["lastCheckError"].asString(), "older than the 5"));
        fixture.setPolicy(5, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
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
UPDRAFT_CASE(TstAgent, eachSystemKeepsTheServiceInItsOwnWay)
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
