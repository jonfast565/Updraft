// Restarts asked for by a signed command: the owner's settings, the warning, putting it off, and the proof that the
// machine started again. Every restart here is a counter: no test restarts the machine it runs on.
#include "Fixture.h"
#include "RestartRig.h"
#include "support/IpcSession.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "TestService.h"
#include "updraft/agent/CommandResult.h"
#include "updraft/agent/RestartEndpoint.h"
#include "updraft/agent/WorkControl.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Fs.h"
#include "updraft/base/LocalTime.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/ipc/Client.h"

#include <map>
#include <string>

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using std::chrono::hours;
using std::chrono::minutes;

namespace
{

fleet::Command command(const std::string& id = "cmd-1")
{
    fleet::Command currentCommand;
    currentCommand.id = id;
    currentCommand.account = "alex";
    currentCommand.serial = 5;
    currentCommand.action = fleet::CommandAction::Restart;
    currentCommand.allMachines = true;
    currentCommand.issued = base::Time::now();
    currentCommand.expires = currentCommand.issued + hours(1);

    return currentCommand;
}

}

class TstRestart
{
public:
    void warnedThenRestartedThenProved()
    {
        RestartRig rig;

        REQUIRE(rig.keeper->start("cmd-1", "Alex"));
        UPDRAFT_COMPARE(rig.phase(), std::string("warning"));
        UPDRAFT_COMPARE(rig.left().count(), minutes(10).count());
        UPDRAFT_COMPARE(rig.keeper->refusal(), std::string("already-planned"));
        rig.pass(minutes(9));
        UPDRAFT_COMPARE(rig.restarts, 0);
        rig.pass(minutes(1));
        UPDRAFT_COMPARE(rig.restarts, 1);
        UPDRAFT_COMPARE(rig.phase(), std::string("restarting"));
        UPDRAFT_COMPARE(rig.keeper->postpone(rig.now + hours(1)), std::string("restarting"));
        REQUIRE(!rig.keeper->cancel("cmd-1"));
        REQUIRE(rig.results.empty()); // not yet: it has only been asked for
        rig.again();                  // the agent alone started again
        REQUIRE(rig.results.empty());
        UPDRAFT_COMPARE(rig.restarts, 1);
        rig.boot = { "boot-2", 30000 };
        rig.again();
        UPDRAFT_COMPARE(rig.results["cmd-1"], std::string("applied/restarted"));
        REQUIRE(rig.saved.empty());
        REQUIRE(rig.keeper->view().isNull());
    }

    void aMachineThatStaysUpIsAFailure()
    {
        RestartRig rig;

        rig.keeper->start("cmd-1", "");
        rig.pass(minutes(10));
        rig.pass(minutes(9));
        REQUIRE(rig.results.empty());
        rig.pass(minutes(2));
        UPDRAFT_COMPARE(rig.results["cmd-1"], std::string("failed/not-restarted"));

        RestartRig bad;
        bad.refuses = "ended with 1";

        bad.keeper->start("cmd-2", "");
        bad.pass(minutes(10));
        UPDRAFT_COMPARE(bad.results["cmd-2"], std::string("failed/exit"));
        REQUIRE(bad.saved.empty());
    }

    void putOffButNeverPastTheOwnersLimit()
    {
        RestartRig rig({ true, 2, 10, {} });

        rig.keeper->start("cmd-1", "");
        UPDRAFT_COMPARE(rig.keeper->postpone(rig.now + minutes(5)), std::string("earlier"));
        UPDRAFT_COMPARE(rig.keeper->postpone(rig.now + hours(1)), std::string());
        UPDRAFT_COMPARE(rig.phase(), std::string("planned"));
        UPDRAFT_COMPARE(rig.left().count(), minutes(60).count());
        rig.pass(minutes(50));
        UPDRAFT_COMPARE(rig.phase(), std::string("warning")); // a full warning again
        UPDRAFT_COMPARE(rig.keeper->postpone(rig.now + hours(100)), std::string());
        UPDRAFT_COMPARE(rig.left().count(), minutes(70).count()); // two hours after it was asked for, not a hundred
        REQUIRE(!rig.keeper->view()["postpone"].asBool(true));

        for (int i = 0; i < 20; ++i)
        {
            rig.pass(minutes(3));
            UPDRAFT_COMPARE(rig.keeper->postpone(rig.now + hours(5)), std::string("limit")); // however often they ask
        }

        rig.pass(minutes(10));
        UPDRAFT_COMPARE(rig.restarts, 1);

        RestartRig never({ true, 0, 10, {} });

        never.keeper->start("cmd-1", "");
        UPDRAFT_COMPARE(never.keeper->postpone(never.now + hours(1)), std::string("limit"));
        UPDRAFT_COMPARE(RestartRig().keeper->postpone(base::Time::now()), std::string("none"));
    }

    void onlyInsideTheOwnersWindow()
    {
        MaintenanceWindow window;
        window.enabled = true;
        window.startMinute = 2 * 60;
        window.endMinute = 4 * 60;
        RestartRig rig({ true, 8, 10, window });
        rig.now = *base::LocalTime::parse("2026-06-10 12:00");

        rig.again();
        rig.keeper->start("cmd-1", "");
        UPDRAFT_COMPARE(rig.phase(), std::string("planned"));
        UPDRAFT_COMPARE(rig.left().count(), minutes(14 * 60).count());
        rig.pass(minutes(14 * 60 - 10));
        UPDRAFT_COMPARE(rig.phase(), std::string("warning"));
        rig.pass(hours(9)); // asleep through the window: nobody is restarted in the morning
        UPDRAFT_COMPARE(rig.restarts, 0);
        UPDRAFT_COMPARE(rig.phase(), std::string("planned"));
        REQUIRE(window.contains(rig.now + rig.left()));
        rig.pass(rig.left() - minutes(10));
        rig.pass(minutes(10));
        UPDRAFT_COMPARE(rig.restarts, 1);
        REQUIRE(window.contains(rig.now));
    }

    void neverIntoRunningWork()
    {
        RestartRig rig;

        rig.keeper->start("cmd-1", "");
        rig.busy = "the package manager";
        rig.pass(minutes(10));
        rig.pass(minutes(10));
        rig.pass(minutes(10));
        UPDRAFT_COMPARE(rig.restarts, 0);
        UPDRAFT_COMPARE(rig.output.find("waiting for the package manager"),
                        rig.output.rfind("waiting for the package manager")); // said once
        REQUIRE(rig.output.find("waiting for the package manager") != std::string::npos);
        rig.busy.clear();
        rig.pass(minutes(1));
        UPDRAFT_COMPARE(rig.restarts, 0); // the person is still being warned
        rig.pass(minutes(9));
        UPDRAFT_COMPARE(rig.restarts, 1);
    }

    void restartedByHandCounts()
    {
        RestartRig rig;

        rig.keeper->start("cmd-1", "");
        rig.keeper->postpone(rig.now + hours(3));
        rig.boot = { "boot-2", 5000 };
        rig.now += minutes(20);
        rig.again();
        UPDRAFT_COMPARE(rig.results["cmd-1"], std::string("applied/restarted"));
        UPDRAFT_COMPARE(rig.restarts, 0);
        REQUIRE(rig.output.find("before its time") != std::string::npos);
    }

    void cancelledRefusedAndDamaged()
    {
        RestartRig rig;

        REQUIRE(!rig.keeper->cancel("cmd-1"));
        rig.keeper->start("cmd-1", "");
        REQUIRE(!rig.keeper->cancel("cmd-2"));
        REQUIRE(rig.keeper->cancel("cmd-1"));
        UPDRAFT_COMPARE(rig.results["cmd-1"], std::string("failed/cancelled"));
        rig.pass(hours(10));
        UPDRAFT_COMPARE(rig.restarts, 0);
        UPDRAFT_COMPARE(RestartRig({ true, 8, 10, {} }, false).keeper->refusal(), std::string("needs-system"));

        for (const char* bad :
        {
            "nonsense", "[]", "{}", R"({"command":"a b","due":"2026-01-01T00:00:00Z","limit":"2026-01-01T00:00:00Z"})",
            R"({"command":"cmd-1","due":"soon","limit":"2026-01-01T00:00:00Z"})"
        })
        {
            rig.saved = bad;
            rig.again();
            REQUIRE(rig.saved.empty());
            REQUIRE(rig.keeper->view().isNull());
        }

        UPDRAFT_COMPARE(rig.restarts, 0);
    }

    // Without an id only a clock that started again is proof; a clock that is merely behind the calendar is not.
    void anotherBoot()
    {
        REQUIRE(BootMark::another({ "a", 5 }, { "b", 9 }));
        REQUIRE(!BootMark::another({ "a", 9 }, { "a", 5 }));
        REQUIRE(BootMark::another({ "", 90000 }, { "", 40000 }));
        REQUIRE(!BootMark::another({ "", 40000 }, { "", 90000 }));

        const BootMark one = ThisBoot::now();
        const BootMark two = ThisBoot::now();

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
        RestartRig rig;

        const auto call = [&](const std::string& m, const Json& p)
        {
            return RestartEndpoint::handle(*rig.keeper, rig.now, m, p);
        };

        REQUIRE(call("restartStatus", {}).result["restart"].isNull());
        UPDRAFT_COMPARE(call("postponeRestart", Json().set("minutes", 60)).error, std::string("none"));
        rig.keeper->start("cmd-1", "Alex");
        UPDRAFT_COMPARE(call("restartStatus", {}).result["restart"]["by"].asString(), std::string("Alex"));

        for (const Json& m : { Json(0), Json(-5), Json(10081), Json("60"), Json(1.5), Json() })
        {
            REQUIRE(call("postponeRestart", Json().set("minutes", m)).failed());
        }

        REQUIRE(!call("postponeRestart", Json().set("minutes", 60)).failed());
        UPDRAFT_COMPARE(rig.left().count(), minutes(60).count());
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

        const auto parsed =
            parse(R"(,"maintenance_window":{"start":"02:00","end":"04:00"},"restart":{"enabled":true})", &err);

        REQUIRE_MESSAGE(parsed, err);
        REQUIRE(parsed->restart.enabled);
        UPDRAFT_COMPARE(parsed->restart.window.startMinute, 120); // the maintenance window, unless it has its own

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

        fleet::Command currentCommand = command();
        currentCommand.overrideWindow = true;
        std::string why;

        REQUIRE(!fleet::CommandCodec::decode(std::string(fleet::CommandCodec::encode(currentCommand)), &why));
        REQUIRE_MESSAGE(why.find("cannot override") != std::string::npos, why);
    }

    // Every action has somebody who obeys it, and what the owner has not switched on is refused with its own reason.
    void everyActionHasItsHandler()
    {
        using fleet::CommandAction;

        const std::map<CommandAction, std::string> expected
        {
            {
                CommandAction::CheckNow,
                ""
            },
            {
                CommandAction::Pause,
                ""
            },
            {
                CommandAction::Resume,
                ""
            },
            {
                CommandAction::Install,
                "no-product"
            },
            {
                CommandAction::Rollback,
                "rollback"
            },
            {
                CommandAction::RunScript,
                "scripts-off"
            },
            {
                CommandAction::Fetch,
                "downloads-off"
            },
            {
                CommandAction::Netboot,
                "netboot-off"
            },
            {
                CommandAction::Packages,
                "packages-off"
            },
            {
                CommandAction::Vm,
                "vms-off"
            },
            {
                CommandAction::Job,
                "no-job"
            },
            {
                CommandAction::Desktop,
                "desktop-off"
            },
            {
                CommandAction::Macro,
                "desktop-off"
            },
            {
                CommandAction::Terminal,
                "terminal-off"
            },
            {
                CommandAction::Restart,
                "restart-off"
            },
            {
                CommandAction::Collect,
                "collect-off"
            },
            {
                CommandAction::Wake,
                "wake-off"
            },
            {
                CommandAction::Uninstall,
                "not-installed"
            },
            {
                CommandAction::Message,
                "messages-off"
            },
            {
                CommandAction::LocalAccount,
                "accounts-off"
            },
            {
                CommandAction::Manage,
                "manage-off"
            }
        };

        Fixture fixture;

        REQUIRE(fixture.init());

        AgentConfig config = fixture.config();
        config.osPackages.enabled = false; // the two that are on from the start
        config.messagesEnabled = false;

        TestService service(config);
        std::string err;

        REQUIRE_MESSAGE(service.start(&err), err);
        UPDRAFT_COMPARE(expected.size(), std::size_t(CommandAction::Manage) + 1); // the last one

        for (const auto& [action, code] : expected)
        {
            fleet::Command command;
            command.id = "cmd-1";
            command.action = action;
            command.product = "nothing";

            const CommandResult result = service.engine().commands().run({ command, {}, {}, false });

            CHECK_MESSAGE(result.code == code, fleet::CommandCodec::actionName(action), " said ", result.code);
            CHECK((result.outcome == "applied") == code.empty());
        }
    }

    // The agent as a whole: off, planned, seen and put off on the person's own socket, stopped by a job command,
    // resumed.
    void inTheAgent()
    {
        Fixture fixture;

        REQUIRE(fixture.init());

        AgentConfig cfg = fixture.config();
        std::string err;
        int restarts = 0;

        const auto fake = [&](TestService& s)
        {
            const auto countRestart = [&]
            {
                ++restarts;
                return std::string();
            };

            const auto firstBoot = []
            {
                return BootMark{ "boot-1", 1 };
            };

            s.engine().machine().restarter = { countRestart, firstBoot, true };
        };

        {
            TestService off(cfg);

            fake(off);
            REQUIRE_MESSAGE(off.start(&err), err);
            UPDRAFT_COMPARE(off.engine().commands().run({ command() }).code, std::string("restart-off"));
            REQUIRE(off.restartEndpoint() == nullptr);
        }

        cfg.restart.enabled = true;

        {
            TestService svc(cfg);

            fake(svc);
            REQUIRE_MESSAGE(svc.start(&err), err);
            REQUIRE(svc.restartEndpoint() != nullptr);
            UPDRAFT_COMPARE(svc.engine().commands().run({ command() }).code, std::string("queued"));
            UPDRAFT_COMPARE(svc.engine().commands().run({ command("cmd-2") }).code, std::string("already-planned"));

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
            UPDRAFT_COMPARE(svc.engine().work().controlCommand(fleet::JobControl::Op::Pause, "cmd-1").refusal,
                            std::string("not-pausable"));
            UPDRAFT_COMPARE(svc.engine().work().controlCommand(fleet::JobControl::Op::Stop, "cmd-1").refusal,
                            std::string());
            REQUIRE(!svc.engine().status().contains("restart"));
            UPDRAFT_COMPARE(svc.engine().commands().run({ command("cmd-3") }).code, std::string("queued"));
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
UPDRAFT_CASE(TstRestart, everyActionHasItsHandler)
UPDRAFT_CASE(TstRestart, inTheAgent)
