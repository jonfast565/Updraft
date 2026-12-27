// The server's list of scripts that run by themselves: which are active is decided by what machines said last.
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "../../apps/updraft-fleet-server/ScheduleList.h"
#include "../accounts/AccountsServer.h"
#include "Store.h"
#include "support/Process.h"
#include "support/TestUtil.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/TaskRun.h"
#include "updraft/fleet/TaskSchedule.h"

using namespace updraft;
using base::Json;
using base::Text;
using fleet::CommandAction;
using test::Store;

namespace
{

fleet::Command scheduled(const std::string& id, std::int64_t serial, base::TimePoint sent, int lastsDays,
                         std::vector<std::string> machines = { Store::kMachine })
{
    fleet::Command c = Store::command(id, serial, CommandAction::RunScript, sent);
    c.machines = std::move(machines);
    c.schedule.emplace();
    c.schedule->name = "Clean up";
    c.schedule->kind = fleet::TaskSchedule::Kind::Rule;
    c.schedule->until = c.issued + std::chrono::days(lastsDays);
    c.schedule->rule = fleet::RuleTimes::make("every weekday at 09:00 and 17:00", fleet::RuleTimes::dayOf(c.issued),
                                              c.issued, c.schedule->until);
    REQUIRE_MESSAGE(c.schedule->problem(c.issued).empty(), c.schedule->problem(c.issued));
    return c;
}

Json active(const Store& s)
{
    return ScheduleList(*s.db).list(s.now, false)["schedules"];
}

Json ended(const Store& s)
{
    return ScheduleList(*s.db).list(s.now, true)["schedules"];
}

}

class TstSchedules
{
public:
    // The list of commands shows a hundred. What still runs has to be found however much was sent since.
    void laterCommandsDoNotHideIt()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url);
            s.push(scheduled("task", 1, s.daysAgo(20), 60), s.daysAgo(20));
            s.result("task", "applied", "scheduled", true, 20);

            for (int i = 0; i < 150; ++i)
            {
                s.script("later-" + std::to_string(i), i + 2, 1);
            }

            for (const Json& c : s.queue->list(s.now)["commands"].array())
            {
                REQUIRE(c["id"].asString() != "task");
            }

            const Json list = active(s);
            UPDRAFT_COMPARE(list.size(), std::size_t(1));
            UPDRAFT_COMPARE(list[0]["id"].asString(), std::string("task"));
            UPDRAFT_COMPARE(list[0]["name"].asString(), std::string("Clean up"));
            UPDRAFT_COMPARE(list[0]["machines"]["scheduled"].asInt(), std::int64_t(1));
            UPDRAFT_COMPARE(list[0]["issued"].asString(),
                            base::Time::toIso(s.daysAgo(20) -
                                              std::chrono::minutes(1))); // when it was signed: "every" counts from it
            fleet::TaskSchedule read;
            std::string why;
            REQUIRE_MESSAGE(fleet::TaskSchedule::read(list[0]["schedule"],
                                                      *base::Time::parseIso(list[0]["issued"].asString()), &read, &why),
                            why);
            UPDRAFT_COMPARE(ended(s).size(), std::size_t(0));
        }
    }

    void whatMachinesSaidLastDecides()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url);
            s.push(scheduled("task", 1, s.daysAgo(2), 60, { Store::kMachine, Store::kOther }), s.daysAgo(2));
            Json list = ended(s); // nobody took it while they could
            UPDRAFT_COMPARE(list.size(), std::size_t(1));
            UPDRAFT_COMPARE(list[0]["machines"]["silent"].asInt(), std::int64_t(2));
            s.result("task", "applied", "scheduled", true, 2);
            s.result("task", "applied", "task-paused", true, 1, Store::kOther);
            list = active(s);
            UPDRAFT_COMPARE(list.size(), std::size_t(1));
            UPDRAFT_COMPARE(list[0]["machines"].dump(),
                            std::string(R"({"ended":0,"paused":1,"refused":0,"scheduled":1,"silent":0,"stopped":0})"));
            REQUIRE(s.queue->list(s.now)["commands"][0]["active"].asBool());
            UPDRAFT_COMPARE(s.queue->list(s.now)["commands"][0]["holding"].asInt(), std::int64_t(2));
            s.result("task", "applied", "task-stopped", true, 0);
            REQUIRE(active(s).size() == 1);
            s.result("task", "refused", "not-allowed", true, 0, Store::kOther);
            UPDRAFT_COMPARE(active(s).size(), std::size_t(0)); // its last day is far off, and it runs nowhere
            list = ended(s);
            UPDRAFT_COMPARE(list[0]["machines"]["stopped"].asInt(), std::int64_t(1));
            UPDRAFT_COMPARE(list[0]["machines"]["refused"].asInt(), std::int64_t(1));
            REQUIRE(!s.queue->list(s.now)["commands"][0]["active"].asBool());
        }
    }

    void whileItCanStillBeTakenItIsActive()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url);
            s.push(scheduled("named", 1, s.now, 60), s.now);
            fleet::Command all = scheduled("all", 2, s.now, 60, {});
            all.allMachines = true;
            s.push(all, s.now);
            UPDRAFT_COMPARE(active(s).size(), std::size_t(2));

            for (const Json& o : active(s).array())
            {
                REQUIRE(o["open"].asBool());
            }

            s.result("named", "refused", "scripts-off", true, 0);
            UPDRAFT_COMPARE(active(s).size(), std::size_t(1)); // everybody it names has answered
            s.result("all", "applied", "scheduled", true, 0);
            s.now += std::chrono::hours(3);
            UPDRAFT_COMPARE(active(s).size(), std::size_t(1));
            REQUIRE(!active(s)[0]["open"].asBool());
            s.now += std::chrono::days(70);
            UPDRAFT_COMPARE(active(s).size(), std::size_t(0)); // no machine reported the end, and it is over
        }
    }

    // 09:00 is another moment for each of them, so their runs have different ids. The latest of each counts.
    void runsOfMachinesInDifferentZonesCountTogether()
    {
        for (const std::string& url : Store::urls())
        {
            Store s(url);
            s.push(scheduled("task", 1, s.daysAgo(5), 60, { Store::kMachine, Store::kOther }), s.daysAgo(5));

            for (const std::string& m : { Store::kMachine, Store::kOther })
            {
                s.result("task", "applied", "scheduled", true, 5, m);
            }

            const auto run = [&](int days, int hour)
            {
                return fleet::TaskRun::id("task", std::chrono::floor<std::chrono::days>(s.daysAgo(days)) +
                                                      std::chrono::hours(hour));
            };

            s.result(run(2, 8), "failed", "exit", true, 2);
            s.result(run(1, 8), "applied", "", true, 1);
            s.result(run(1, 17), "failed", "exit", true, 1, Store::kOther);
            const Json o = active(s)[0];
            UPDRAFT_COMPARE(o["last"].dump(), std::string(R"({"applied":1,"failed":1,"running":0})"));
            UPDRAFT_COMPARE(o["last_run"].asString(), base::Time::toIso(s.daysAgo(1)));
            s.result(run(0, 17), "applied", "started", false, 0, Store::kOther);
            UPDRAFT_COMPARE(active(s)[0]["last"].dump(), std::string(R"({"applied":1,"failed":0,"running":1})"));
        }
    }

    void overTheApiAndTheCommandLine()
    {
        test::TempDir dir;
        const std::string file = dir.filePath("fleet.sqlite");

        const auto now = base::Time::now();
        {
            Store s("sqlite:" + file);
            fleet::Command c = scheduled("task", 1, now, 30);
            s.push(c, now);
            s.result("task", "applied", "scheduled", true, 0);
            c = scheduled("gone", 2, now, 30);
            s.push(c, now);
            s.result("gone", "applied", "task-stopped", true, 0);
        }

        test::AccountsServer s(file);
        s.start();
        s.add("vera", accounts::Role::Viewer);
        const std::string vera = s.token("vera");
        UPDRAFT_COMPARE(s.call("GET", "/admin/schedules", "").status, 401);
        UPDRAFT_COMPARE(s.call("POST", "/admin/schedules", vera, Json()).status == 200, false);
        UPDRAFT_COMPARE(s.call("GET", "/admin/schedules", vera).body["schedules"][0]["id"].asString(),
                        std::string("task"));
        UPDRAFT_COMPARE(s.call("GET", "/admin/schedules?ended=1", vera).body["schedules"][0]["id"].asString(),
                        std::string("gone"));
        const auto ctl = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(),
            {
                "fleet", "schedules", "--server", s.base(), "--token-file", ::updraft::test::tokenFile(vera)
            });
            test::Process p;
            p.start(UPDRAFTCTL_EXE, args);
            REQUIRE(p.waitForFinished(60000));
            return std::pair(p.exitCode(), p.readAllStandardOutput() + p.readAllStandardError());
        };

        const std::string text = ctl({}).second;

        for (const char* part : { "task  Clean up\n", "very weekday at 09:00 and 17:00", "1 active", "next 20" })
        {
            REQUIRE_MESSAGE(Text::contains(text, part), text);
        }

        REQUIRE(!Text::contains(text, "gone"));
        REQUIRE(Text::contains(ctl({ "--ended" }).second, "1 stopped"));
        REQUIRE(Json::parse(ctl({ "--json" }).second));
    }
};

UPDRAFT_CASE(TstSchedules, laterCommandsDoNotHideIt)
UPDRAFT_CASE(TstSchedules, whatMachinesSaidLastDecides)
UPDRAFT_CASE(TstSchedules, whileItCanStillBeTakenItIsActive)
UPDRAFT_CASE(TstSchedules, runsOfMachinesInDifferentZonesCountTogether)
UPDRAFT_CASE(TstSchedules, overTheApiAndTheCommandLine)
