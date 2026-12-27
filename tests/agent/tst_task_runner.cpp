// Scheduled scripts and messages as the agent keeps them: with a clock of the test's own, and nothing that really runs.
#include "updraft/agent/MessageEndpoint.h"
#include "updraft/agent/MessageKeeper.h"
#include "updraft/agent/TaskRunner.h"
#include "updraft/base/LocalTime.h"

#include "Test.h"
#include "TestFleet.h"
#include "TestLoop.h"

#include <map>

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using std::chrono::hours;
using std::chrono::minutes;

namespace
{

struct Runner
{
    base::TimePoint issued = *base::Time::parseIso("2026-12-20T12:00:00Z"), now = issued;
    test::TestFleet fleet{ now };
    Trust trust;
    std::string refuses, saved;
    bool starts = true;
    std::vector<std::string> ran;
    std::map<std::string, std::string> results;
    std::unique_ptr<TaskRunner> tasks;

    Runner()
    {
        fleet.person("alex", { "command:run-script" }, "Alex");
        trust = fleet.trust();
        again();
    }

    void again() // the agent stops and starts
    {
        TaskRunner::Host h;
        h.now = [this]
        {
            return now;
        };

        h.trust = [this]() -> const Trust&
        {
            return trust;
        };

        h.refusal = [this](const fleet::Script&)
        {
            return refuses;
        };

        h.start = [this](const fleet::Command& run, const fleet::ApprovedBy& by)
        {
            REQUIRE(saved.find(base::Time::toIso(now).substr(0, 13)) !=
                    std::string::npos); // the slot is written down before anything starts
            UPDRAFT_COMPARE(by.describe(), std::string("Alex"));
            ran.push_back(run.id + " " + run.script.body);
            return starts;
        };

        h.result = [this](const std::string& id, const std::string& o, const std::string& code)
        {
            results[id] = o + "/" + code;
        };

        h.save = [this](const std::string& s)
        {
            saved = s;
        };

        h.log = [](const std::string&, const std::string&) {};
        tasks = std::make_unique<TaskRunner>(test::TestLoop::loop(), "ab12", std::move(h));

        if (!saved.empty())
        {
            tasks->resume(saved);
        }
    }

    std::string add(const std::string& id = "cmd-1", hours lasts = hours(3), const std::string& rule = {})
    {
        fleet::Command c;
        c.id = id;
        c.action = fleet::CommandAction::RunScript;
        c.script.interpreter = "sh";
        c.script.body = "true";
        c.issued = issued;
        c.schedule.emplace();
        c.schedule->name = "Clean up";
        c.schedule->kind = fleet::TaskSchedule::Kind::Every;
        c.schedule->until = issued + lasts;

        if (!rule.empty())
        {
            c.schedule->kind = fleet::TaskSchedule::Kind::Rule;
            c.schedule->rule = fleet::RuleTimes::make(rule, fleet::RuleTimes::dayOf(issued), issued, c.schedule->until);
            UPDRAFT_COMPARE(c.schedule->problem(issued), std::string());
        }

        fleet::ApprovedBy by;
        by.approvers.push_back({ "alex", {}, {} });
        return tasks->add(c, by);
    }

    void at(minutes after)
    {
        now = issued + after;
        tasks->look();
    }
};

struct Messages
{
    base::TimePoint now = base::Time::now();
    std::string saved;
    int changes = 0;
    std::map<std::string, std::string> results;
    std::unique_ptr<MessageKeeper> keeper;

    Messages() { again(); }

    void again()
    {
        MessageKeeper::Host h;
        h.now = [this]
        {
            return now;
        };

        h.result = [this](const std::string& id, const std::string& o, const std::string& code)
        {
            results[id] = o + "/" + code;
        };

        h.save = [this](const std::string& s)
        {
            saved = s;
        };

        h.changed = [this]
        {
            ++changes;
        };

        keeper = std::make_unique<MessageKeeper>(test::TestLoop::loop(), std::move(h));
        keeper->resume(saved);
    }

    std::string add(const std::string& id, hours lasts = hours(1))
    {
        return keeper->add(id, "Alex", { "Hello", "The printer moved", true }, now + lasts);
    }
};

} // namespace

class TstTaskRunner
{
public:
    void everySlotRunsOnceAlsoAcrossARestart()
    {
        Runner r;
        UPDRAFT_COMPARE(r.add(), std::string());
        r.at(minutes(59));
        REQUIRE(r.ran.empty());
        r.at(minutes(61));
        UPDRAFT_COMPARE(r.ran.size(), std::size_t(1));
        UPDRAFT_COMPARE(r.ran[0], std::string("cmd-1.20261220T130000Z true"));
        UPDRAFT_COMPARE(r.results["cmd-1.20261220T130000Z"], std::string("applied/started"));
        r.again();
        r.at(minutes(70));
        UPDRAFT_COMPARE(r.ran.size(), std::size_t(1));
        r.at(minutes(120));
        UPDRAFT_COMPARE(r.ran.size(), std::size_t(2));
        r.at(minutes(300));
        UPDRAFT_COMPARE(r.results["cmd-1"], std::string("applied/task-ended"));
        REQUIRE(r.saved.empty());
        REQUIRE(!r.tasks->holds("cmd-1"));
    }

    void aScheduleInWordsRunsAtEachOfItsTimes()
    {
        Runner r;
        const auto wall = [&r](int after)
        {
            return base::LocalTime::text(r.issued + hours(after)).substr(11);
        }; // whatever the zone of the test

        UPDRAFT_COMPARE(r.add("cmd-1", hours(24 * 3), "every day at " + wall(1) + " and " + wall(5)), std::string());
        r.at(minutes(59));
        REQUIRE(r.ran.empty());
        r.at(minutes(61));
        r.at(minutes(62));
        UPDRAFT_COMPARE(r.ran.size(), std::size_t(1));
        r.again();
        r.at(minutes(70));
        UPDRAFT_COMPARE(r.ran.size(), std::size_t(1));
        r.at(minutes(5 * 60 + 40)); // it was off, and still runs it
        UPDRAFT_COMPARE(r.ran.size(), std::size_t(2));
        r.at(minutes(24 * 60 + 61));
        UPDRAFT_COMPARE(r.ran.size(), std::size_t(3));
        r.at(minutes(24 * 60 * 5));
        UPDRAFT_COMPARE(r.results["cmd-1"], std::string("applied/task-ended"));
    }

    void aTaskThatNeverRanIsAFailure()
    {
        Runner r;
        r.add();
        r.at(minutes(600));
        REQUIRE(r.ran.empty());
        UPDRAFT_COMPARE(r.results["cmd-1"], std::string("failed/task-missed"));
    }

    void itWaitsForItsTurnAndSaysWhyItMayNot()
    {
        Runner r;
        r.add();
        r.refuses = "busy";
        r.at(minutes(61));
        REQUIRE(r.results.empty());
        r.refuses = "scripts-off";
        r.at(minutes(62));
        UPDRAFT_COMPARE(r.results["cmd-1.20261220T130000Z"], std::string("refused/scripts-off"));
        r.refuses = {};
        r.at(minutes(63));
        REQUIRE(r.ran.empty()); // that slot is used
        r.starts = false;
        r.at(minutes(121));
        UPDRAFT_COMPARE(r.results["cmd-1.20261220T140000Z"], std::string("failed/start"));
    }

    void anApproverWhoMayNoMoreEndsIt()
    {
        Runner r;
        r.add();
        r.trust = Trust();
        r.at(minutes(61));
        UPDRAFT_COMPARE(r.results["cmd-1.20261220T130000Z"], std::string("refused/certificate-ended"));
        REQUIRE(r.tasks->holds("cmd-1"));
        r.fleet.account("alex").may = { "command:install" };
        r.trust = r.fleet.trust();
        r.at(minutes(121));
        UPDRAFT_COMPARE(r.results["cmd-1"], std::string("refused/not-allowed"));
        REQUIRE(!r.tasks->holds("cmd-1"));
        REQUIRE(r.ran.empty());
    }

    void pausedAndStoppedByHand()
    {
        Runner r;
        r.add();
        REQUIRE(r.tasks->pause("cmd-1", true));
        REQUIRE(!r.tasks->pause("cmd-1", true));
        r.at(minutes(61));
        REQUIRE(r.ran.empty());
        UPDRAFT_COMPARE(r.results["cmd-1"], std::string("applied/task-paused"));
        REQUIRE(r.tasks->pause("cmd-1", false));
        UPDRAFT_COMPARE(r.results["cmd-1"], std::string("applied/scheduled"));
        REQUIRE(r.tasks->stop("cmd-1"));
        REQUIRE(!r.tasks->stop("cmd-1"));
        r.at(minutes(121));
        REQUIRE(r.ran.empty());
        UPDRAFT_COMPARE(r.results["cmd-1"], std::string("applied/task-stopped"));
    }

    void aDamagedRecordRunsNothing()
    {
        Runner r;
        r.saved = "[{\"id\":\"cmd-1\"}]";
        r.again();
        r.at(minutes(61));
        REQUIRE(r.ran.empty());
        UPDRAFT_COMPARE(r.saved, std::string("[{\"id\":\"cmd-1\"}]"));
    }

    void aMessageIsShownOnceSomebodySaysSo()
    {
        Messages m;
        UPDRAFT_COMPARE(m.add("cmd-1"), std::string());
        m.again();
        const Json seen = MessageEndpoint::handle(*m.keeper, "messages", {}).result["messages"];
        UPDRAFT_COMPARE(seen.size(), std::size_t(1));
        UPDRAFT_COMPARE(seen[0]["by"].asString(), std::string("Alex"));
        UPDRAFT_COMPARE(seen[0]["title"].asString(), std::string("Hello"));
        REQUIRE(seen[0]["urgent"].asBool());
        REQUIRE(m.results.empty());

        for (const Json& bad : { Json(), Json().set("id", 5), Json().set("id", "cmd-2") })
        {
            REQUIRE(MessageEndpoint::handle(*m.keeper, "messageShown", bad).failed());
        }

        REQUIRE(!MessageEndpoint::handle(*m.keeper, "messageShown", Json().set("id", "cmd-1")).failed());
        UPDRAFT_COMPARE(m.results["cmd-1"], std::string("applied/shown"));
        REQUIRE(m.saved.empty());
        REQUIRE(MessageEndpoint::handle(*m.keeper, "pause", {}).failed()); // nothing else
    }

    void aMessageNobodySawSaysSo()
    {
        Messages m;

        for (std::size_t i = 0; i < MessageKeeper::kMost; ++i)
        {
            UPDRAFT_COMPARE(m.add("cmd-" + std::to_string(i), hours(i + 1)), std::string());
        }

        UPDRAFT_COMPARE(m.add("one-more"), std::string("too-many"));
        m.now += hours(1);
        m.keeper->look();
        UPDRAFT_COMPARE(m.results.size(), std::size_t(1));
        UPDRAFT_COMPARE(m.results["cmd-0"], std::string("failed/not-shown"));
        m.saved = "damaged";
        m.again();
        UPDRAFT_COMPARE(m.keeper->view().size(), std::size_t(0));
    }
};

UPDRAFT_CASE(TstTaskRunner, everySlotRunsOnceAlsoAcrossARestart)
UPDRAFT_CASE(TstTaskRunner, aScheduleInWordsRunsAtEachOfItsTimes)
UPDRAFT_CASE(TstTaskRunner, aTaskThatNeverRanIsAFailure)
UPDRAFT_CASE(TstTaskRunner, itWaitsForItsTurnAndSaysWhyItMayNot)
UPDRAFT_CASE(TstTaskRunner, anApproverWhoMayNoMoreEndsIt)
UPDRAFT_CASE(TstTaskRunner, pausedAndStoppedByHand)
UPDRAFT_CASE(TstTaskRunner, aDamagedRecordRunsNothing)
UPDRAFT_CASE(TstTaskRunner, aMessageIsShownOnceSomebodySaysSo)
UPDRAFT_CASE(TstTaskRunner, aMessageNobodySawSaysSo)
