// Restarts asked for by a signed command: the owner's settings, the warning, putting it off, and the proof that the machine
// started again. Every restart here is a counter: no test restarts the machine it runs on.
#include "RootText.h"
#include "AgentFixture.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/RestartEndpoint.h"
#include "updraft/agent/RestartKeeper.h"
#include "updraft/base/Fs.h"
#include "updraft/base/LocalTime.h"
#include "updraft/ipc/Client.h"

#include "IpcPeers.h"
#include "Test.h"
#include "TestLoop.h"
#include "TestUtil.h"

#include <map>

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using std::chrono::hours;
using std::chrono::minutes;
using std::chrono::seconds;

namespace
{

struct Rig
{
    base::TimePoint now = base::Time::now();
    BootMark boot{ "boot-1", 1000000 };
    int restarts = 0;
    std::string refuses, busy, saved, output;
    std::map<std::string, std::string> results;
    std::unique_ptr<RestartKeeper> keeper;

    explicit Rig(AgentConfig::Restart c = { true, 8, 10, {} }, bool root = true)
        : config(c),
          isRoot(root)
    {
        again();
    }

    // The agent stops and starts, with what it had saved.
    void again()
    {
        RestartKeeper::Host h;
        h.now = [this]
        {
            return now;
        };

        h.boot = [this]
        {
            return boot;
        };

        h.restart = [this]
        {
            ++restarts;
            return refuses;
        };

        h.busy = [this]
        {
            return busy;
        };

        h.line = [this](const std::string&, std::int64_t seq, const std::string& t)
        {
            REQUIRE(seq == ++lines);
            output += t;
        };

        h.result = [this](const std::string& id, const std::string& o, const std::string& code, const std::string&)
        {
            results[id] = o + "/" + code;
        };

        h.save = [this](const std::string& s)
        {
            saved = s;
        };

        h.changed = [] {};
        keeper = std::make_unique<RestartKeeper>(test::TestLoop::loop(), config, isRoot, std::move(h));

        if (!saved.empty())
        {
            keeper->resume(saved);
        }
    }

    void pass(seconds s)
    {
        now += s;
        keeper->tick();
    }

    std::string phase() const { return keeper->view()["phase"].asString(); }

    minutes left() const
    {
        return std::chrono::duration_cast<minutes>(*base::Time::parseIso(keeper->view()["at"].asString()) - now +
                                                   seconds(1));
    }

    AgentConfig::Restart config;
    bool isRoot;
    std::int64_t lines = 0;
};

fleet::Command command(const std::string& id = "cmd-1")
{
    fleet::Command c;
    c.id = id;
    c.account = "alex";
    c.serial = 5;
    c.action = fleet::CommandAction::Restart;
    c.allMachines = true;
    c.issued = base::Time::now();
    c.expires = c.issued + hours(1);
    return c;
}

} // namespace

class TstRestart
{
public:
    void warnedThenRestartedThenProved()
    {
        Rig r;
        REQUIRE(r.keeper->start("cmd-1", "Alex"));
        UPDRAFT_COMPARE(r.phase(), std::string("warning"));
        UPDRAFT_COMPARE(r.left().count(), minutes(10).count());
        UPDRAFT_COMPARE(r.keeper->refusal(), std::string("already-planned"));
        r.pass(minutes(9));
        UPDRAFT_COMPARE(r.restarts, 0);
        r.pass(minutes(1));
        UPDRAFT_COMPARE(r.restarts, 1);
        UPDRAFT_COMPARE(r.phase(), std::string("restarting"));
        UPDRAFT_COMPARE(r.keeper->postpone(r.now + hours(1)), std::string("restarting"));
        REQUIRE(!r.keeper->cancel("cmd-1"));
        REQUIRE(r.results.empty()); // not yet: it has only been asked for
        r.again();                  // the agent alone started again
        REQUIRE(r.results.empty());
        UPDRAFT_COMPARE(r.restarts, 1);
        r.boot = { "boot-2", 30000 };
        r.again();
        UPDRAFT_COMPARE(r.results["cmd-1"], std::string("applied/restarted"));
        REQUIRE(r.saved.empty());
        REQUIRE(r.keeper->view().isNull());
    }

    void aMachineThatStaysUpIsAFailure()
    {
        Rig r;
        r.keeper->start("cmd-1", "");
        r.pass(minutes(10));
        r.pass(minutes(9));
        REQUIRE(r.results.empty());
        r.pass(minutes(2));
        UPDRAFT_COMPARE(r.results["cmd-1"], std::string("failed/not-restarted"));
        Rig bad;
        bad.refuses = "ended with 1";
        bad.keeper->start("cmd-2", "");
        bad.pass(minutes(10));
        UPDRAFT_COMPARE(bad.results["cmd-2"], std::string("failed/exit"));
        REQUIRE(bad.saved.empty());
    }

    void putOffButNeverPastTheOwnersLimit()
    {
        Rig r({ true, 2, 10, {} });
        r.keeper->start("cmd-1", "");
        UPDRAFT_COMPARE(r.keeper->postpone(r.now + minutes(5)), std::string("earlier"));
        UPDRAFT_COMPARE(r.keeper->postpone(r.now + hours(1)), std::string());
        UPDRAFT_COMPARE(r.phase(), std::string("planned"));
        UPDRAFT_COMPARE(r.left().count(), minutes(60).count());
        r.pass(minutes(50));
        UPDRAFT_COMPARE(r.phase(), std::string("warning")); // a full warning again
        UPDRAFT_COMPARE(r.keeper->postpone(r.now + hours(100)), std::string());
        UPDRAFT_COMPARE(r.left().count(), minutes(70).count()); // two hours after it was asked for, not a hundred
        REQUIRE(!r.keeper->view()["postpone"].asBool(true));

        for (int i = 0; i < 20; ++i)
        {
            r.pass(minutes(3));
            UPDRAFT_COMPARE(r.keeper->postpone(r.now + hours(5)), std::string("limit")); // however often they ask
        }

        r.pass(minutes(10));
        UPDRAFT_COMPARE(r.restarts, 1);

        Rig never({ true, 0, 10, {} });
        never.keeper->start("cmd-1", "");
        UPDRAFT_COMPARE(never.keeper->postpone(never.now + hours(1)), std::string("limit"));
        UPDRAFT_COMPARE(Rig().keeper->postpone(base::Time::now()), std::string("none"));
    }

    void onlyInsideTheOwnersWindow()
    {
        MaintenanceWindow w;
        w.enabled = true;
        w.startMinute = 2 * 60;
        w.endMinute = 4 * 60;
        Rig r({ true, 8, 10, w });
        r.now = *base::LocalTime::parse("2026-06-10 12:00");
        r.again();
        r.keeper->start("cmd-1", "");
        UPDRAFT_COMPARE(r.phase(), std::string("planned"));
        UPDRAFT_COMPARE(r.left().count(), minutes(14 * 60).count());
        r.pass(minutes(14 * 60 - 10));
        UPDRAFT_COMPARE(r.phase(), std::string("warning"));
        r.pass(hours(9)); // asleep through the window: nobody is restarted in the morning
        UPDRAFT_COMPARE(r.restarts, 0);
        UPDRAFT_COMPARE(r.phase(), std::string("planned"));
        REQUIRE(w.contains(r.now + r.left()));
        r.pass(r.left() - minutes(10));
        r.pass(minutes(10));
        UPDRAFT_COMPARE(r.restarts, 1);
        REQUIRE(w.contains(r.now));
    }

    void neverIntoRunningWork()
    {
        Rig r;
        r.keeper->start("cmd-1", "");
        r.busy = "the package manager";
        r.pass(minutes(10));
        r.pass(minutes(10));
        r.pass(minutes(10));
        UPDRAFT_COMPARE(r.restarts, 0);
        UPDRAFT_COMPARE(r.output.find("waiting for the package manager"),
                        r.output.rfind("waiting for the package manager")); // said once
        REQUIRE(r.output.find("waiting for the package manager") != std::string::npos);
        r.busy.clear();
        r.pass(minutes(1));
        UPDRAFT_COMPARE(r.restarts, 0); // the person is still being warned
        r.pass(minutes(9));
        UPDRAFT_COMPARE(r.restarts, 1);
    }

    void restartedByHandCounts()
    {
        Rig r;
        r.keeper->start("cmd-1", "");
        r.keeper->postpone(r.now + hours(3));
        r.boot = { "boot-2", 5000 };
        r.now += minutes(20);
        r.again();
        UPDRAFT_COMPARE(r.results["cmd-1"], std::string("applied/restarted"));
        UPDRAFT_COMPARE(r.restarts, 0);
        REQUIRE(r.output.find("before its time") != std::string::npos);
    }

    void cancelledRefusedAndDamaged()
    {
        Rig r;
        REQUIRE(!r.keeper->cancel("cmd-1"));
        r.keeper->start("cmd-1", "");
        REQUIRE(!r.keeper->cancel("cmd-2"));
        REQUIRE(r.keeper->cancel("cmd-1"));
        UPDRAFT_COMPARE(r.results["cmd-1"], std::string("failed/cancelled"));
        r.pass(hours(10));
        UPDRAFT_COMPARE(r.restarts, 0);
        UPDRAFT_COMPARE(Rig({ true, 8, 10, {} }, false).keeper->refusal(), std::string("needs-system"));

        for (const char* bad :
        {
            "nonsense", "[]", "{}", R"({"command":"a b","due":"2026-01-01T00:00:00Z","limit":"2026-01-01T00:00:00Z"})",
            R"({"command":"cmd-1","due":"soon","limit":"2026-01-01T00:00:00Z"})"
        })
        {
            r.saved = bad;
            r.again();
            REQUIRE(r.saved.empty());
            REQUIRE(r.keeper->view().isNull());
        }

        UPDRAFT_COMPARE(r.restarts, 0);
    }

    // Without an id only a clock that started again is proof; a clock that is merely behind the calendar is not.
    void anotherBoot()
    {
        REQUIRE(BootMark::another({ "a", 5 }, { "b", 9 }));
        REQUIRE(!BootMark::another({ "a", 9 }, { "a", 5 }));
        REQUIRE(BootMark::another({ "", 90000 }, { "", 40000 }));
        REQUIRE(!BootMark::another({ "", 40000 }, { "", 90000 }));
        const BootMark one = BootMark::now(), two = BootMark::now();
        REQUIRE(one.uptimeMs > 0);
#ifndef _WIN32
        REQUIRE(!one.id.empty());
#endif
        REQUIRE(!BootMark::another(one, two));
        const auto tool = Reboot::command(); // a small container has none; run() then says so
#if defined(_WIN32) || defined(__APPLE__)
        REQUIRE(!tool.empty());
#endif

        if (!tool.empty())
        {
            REQUIRE(base::Fs::isAbsolute(tool.front()));
        }
    }

    void thePersonsSocket()
    {
        Rig r;
        const auto call = [&](const std::string& m, const Json& p)
        {
            return RestartEndpoint::handle(*r.keeper, r.now, m, p);
        };

        REQUIRE(call("restartStatus", {}).result["restart"].isNull());
        UPDRAFT_COMPARE(call("postponeRestart", Json().set("minutes", 60)).error, std::string("none"));
        r.keeper->start("cmd-1", "Alex");
        UPDRAFT_COMPARE(call("restartStatus", {}).result["restart"]["by"].asString(), std::string("Alex"));

        for (const Json& m : { Json(0), Json(-5), Json(10081), Json("60"), Json(1.5), Json() })
        {
            REQUIRE(call("postponeRestart", Json().set("minutes", m)).failed());
        }

        REQUIRE(!call("postponeRestart", Json().set("minutes", 60)).failed());
        UPDRAFT_COMPARE(r.left().count(), minutes(60).count());
        REQUIRE(call("pause", {}).failed()); // nothing else
    }

    void theOwnersSettings()
    {
        const auto parse = [](const std::string& extra, std::string* err)
        {
            return AgentConfig::fromJson(
                R"({"policy_repo":"a/b","root_certificate":")" UPDRAFT_TEST_ROOT
                R"(","machine_id":"m","platform":"linux-x64","state_dir":"/s","ipc_name":"i")" +
                    extra + "}",
                err);
        };

        std::string err;
        REQUIRE_MESSAGE(parse("", &err), err);
        REQUIRE(!parse("", &err)->restart.enabled);
        REQUIRE(!parse(R"(,"restart":{"defer_hours":4})", &err)->restart.enabled);
        const auto c =
            parse(R"(,"maintenance_window":{"start":"02:00","end":"04:00"},"restart":{"enabled":true})", &err);
        REQUIRE_MESSAGE(c, err);
        REQUIRE(c->restart.enabled);
        UPDRAFT_COMPARE(c->restart.window.startMinute, 120); // the maintenance window, unless it has its own
        const auto own = parse(
            R"(,"maintenance_window":{"start":"02:00","end":"04:00"},"restart":{"enabled":true,"window":{"start":"12:00","end":"13:00"}})",
            &err);
        UPDRAFT_COMPARE(own->restart.window.startMinute, 720);
        UPDRAFT_COMPARE(own->maintenanceWindow.startMinute, 120);

        for (const char* bad :
        {
            R"({"defer_hours":169})", R"({"defer_hours":-1})", R"({"warn_minutes":0})", R"({"warn_minutes":121})",
            R"({"window":{"start":"25:00","end":"26:00"}})"
        })
        {
            REQUIRE_MESSAGE(!parse(std::string(R"(,"restart":)") + bad, &err), bad);
        }
    }

    void theCommand()
    {
        const std::string json = std::string(fleet::CommandCodec::encode(command()));
        const auto back = fleet::CommandCodec::decode(json);
        REQUIRE(back);
        REQUIRE(back->action == fleet::CommandAction::Restart);
        fleet::Command c = command();
        c.overrideWindow = true;
        std::string why;
        REQUIRE(!fleet::CommandCodec::decode(std::string(fleet::CommandCodec::encode(c)), &why));
        REQUIRE_MESSAGE(why.find("cannot override") != std::string::npos, why);
    }

    // The agent as a whole: off, planned, seen and put off on the person's own socket, stopped by a job command, resumed.
    void inTheAgent()
    {
        Fixture f;
        REQUIRE(f.init());
        AgentConfig cfg = f.config();
        std::string err;
        int restarts = 0;
        const auto fake = [&](TestService& s)
        {
            s.engine().setRestarter(
            {
                [&]
                {
                    ++restarts;
                    return std::string();
                },
                []
                {
                    return BootMark{ "boot-1", 1 };
                },
                true
            });
        };

        {
            TestService off(cfg);
            fake(off);
            REQUIRE_MESSAGE(off.start(&err), err);
            UPDRAFT_COMPARE(off.engine().startRestart(command()), std::string("restart-off"));
            REQUIRE(off.restartEndpoint() == nullptr);
        }

        cfg.restart.enabled = true;

        {
            TestService svc(cfg);
            fake(svc);
            REQUIRE_MESSAGE(svc.start(&err), err);
            REQUIRE(svc.restartEndpoint() != nullptr);
            UPDRAFT_COMPARE(svc.engine().startRestart(command()), std::string());
            UPDRAFT_COMPARE(svc.engine().startRestart(command("cmd-2")), std::string("already-planned"));
            updraft::test::IpcSession person(updraft::test::TestLoop::loop());
            REQUIRE_MESSAGE(person.connectTo(ipc::Client::restartName(cfg.ipcName)), person.error());
            UPDRAFT_COMPARE(person.callSync("restartStatus").result["restart"]["phase"].asString(),
                            std::string("warning"));
            REQUIRE(!person.callSync("postponeRestart", { { "minutes", 120 } }).failed());
            REQUIRE(person.callSync("status").failed()); // this socket is for nothing else
            UPDRAFT_COMPARE(svc.engine().status()["restart"]["phase"].asString(), std::string("planned"));
        }

        {
            TestService svc(cfg); // the plan outlives the agent
            fake(svc);
            REQUIRE_MESSAGE(svc.start(&err), err);
            UPDRAFT_COMPARE(svc.engine().status()["restart"]["command"].asString(), std::string("cmd-1"));
            UPDRAFT_COMPARE(svc.engine().controlWork(fleet::JobControl::Op::Pause, "cmd-1").refusal,
                            std::string("not-pausable"));
            UPDRAFT_COMPARE(svc.engine().controlWork(fleet::JobControl::Op::Stop, "cmd-1").refusal, std::string());
            REQUIRE(!svc.engine().status().contains("restart"));
            UPDRAFT_COMPARE(svc.engine().startRestart(command("cmd-3")), std::string());
        }

        cfg.restart.enabled = false; // the owner turned it off while one was planned
        TestService svc(cfg);
        fake(svc);
        REQUIRE_MESSAGE(svc.start(&err), err);
        REQUIRE(svc.engine().db().setting("restart.plan").empty());
        UPDRAFT_COMPARE(restarts, 0);
        const ipc::Peer stranger{ true, 4242, false, false };
        REQUIRE(!AgentService::authorize("postponeRestart", stranger).empty());
    }
};

UPDRAFT_CASE(TstRestart, warnedThenRestartedThenProved)
UPDRAFT_CASE(TstRestart, aMachineThatStaysUpIsAFailure)
UPDRAFT_CASE(TstRestart, putOffButNeverPastTheOwnersLimit)
UPDRAFT_CASE(TstRestart, onlyInsideTheOwnersWindow)
UPDRAFT_CASE(TstRestart, neverIntoRunningWork)
UPDRAFT_CASE(TstRestart, restartedByHandCounts)
UPDRAFT_CASE(TstRestart, cancelledRefusedAndDamaged)
UPDRAFT_CASE(TstRestart, anotherBoot)
UPDRAFT_CASE(TstRestart, thePersonsSocket)
UPDRAFT_CASE(TstRestart, theOwnersSettings)
UPDRAFT_CASE(TstRestart, theCommand)
UPDRAFT_CASE(TstRestart, inTheAgent)
