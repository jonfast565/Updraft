// Scheduled scripts and messages as the agent keeps them: with a clock of the test's own, and nothing that really runs.
#include "Messages.h"
#include "support/Test.h"
#include "TaskRunnerTrial.h"
#include "updraft/agent/MessageEndpoint.h"
#include "updraft/agent/MessageKeeper.h"
#include "updraft/base/LocalTime.h"

using namespace updraft;
using namespace updraft::agent;
using base::Json;
using std::chrono::hours;
using std::chrono::minutes;

class TstTaskRunner
{
public:
    void everySlotRunsOnceAlsoAcrossARestart()
    {
        TaskRunnerTrial trial;

        UPDRAFT_COMPARE(trial.add(), std::string());
        trial.at(minutes(59));
        REQUIRE(trial.ran.empty());
        trial.at(minutes(61));
        UPDRAFT_COMPARE(trial.ran.size(), std::size_t(1));
        UPDRAFT_COMPARE(trial.ran[0], std::string("cmd-1.20261220T130000Z true"));
        UPDRAFT_COMPARE(trial.results["cmd-1.20261220T130000Z"], std::string("applied/started"));
        trial.again();
        trial.at(minutes(70));
        UPDRAFT_COMPARE(trial.ran.size(), std::size_t(1));
        trial.at(minutes(120));
        UPDRAFT_COMPARE(trial.ran.size(), std::size_t(2));
        trial.at(minutes(300));
        UPDRAFT_COMPARE(trial.results["cmd-1"], std::string("applied/task-ended"));
        REQUIRE(trial.saved.empty());
        REQUIRE(!trial.tasks->holds("cmd-1"));
    }

    void aScheduleInWordsRunsAtEachOfItsTimes()
    {
        TaskRunnerTrial trial;

        const auto wall = [&trial](int after)
        {
            return base::LocalTime::text(trial.issued + hours(after)).substr(11);
        }; // whatever the zone of the test

        UPDRAFT_COMPARE(trial.add("cmd-1", hours(24 * 3), "every day at " + wall(1) + " and " + wall(5)),
                        std::string());
        trial.at(minutes(59));
        REQUIRE(trial.ran.empty());
        trial.at(minutes(61));
        trial.at(minutes(62));
        UPDRAFT_COMPARE(trial.ran.size(), std::size_t(1));
        trial.again();
        trial.at(minutes(70));
        UPDRAFT_COMPARE(trial.ran.size(), std::size_t(1));
        trial.at(minutes(5 * 60 + 40)); // it was off, and still runs it
        UPDRAFT_COMPARE(trial.ran.size(), std::size_t(2));
        trial.at(minutes(24 * 60 + 61));
        UPDRAFT_COMPARE(trial.ran.size(), std::size_t(3));
        trial.at(minutes(24 * 60 * 5));
        UPDRAFT_COMPARE(trial.results["cmd-1"], std::string("applied/task-ended"));
    }

    void aTaskThatNeverRanIsAFailure()
    {
        TaskRunnerTrial trial;

        trial.add();
        trial.at(minutes(600));
        REQUIRE(trial.ran.empty());
        UPDRAFT_COMPARE(trial.results["cmd-1"], std::string("failed/task-missed"));
    }

    void itWaitsForItsTurnAndSaysWhyItMayNot()
    {
        TaskRunnerTrial trial;

        trial.add();
        trial.refuses = "busy";
        trial.at(minutes(61));
        REQUIRE(trial.results.empty());
        trial.refuses = "scripts-off";
        trial.at(minutes(62));
        UPDRAFT_COMPARE(trial.results["cmd-1.20261220T130000Z"], std::string("refused/scripts-off"));
        trial.refuses = {};
        trial.at(minutes(63));
        REQUIRE(trial.ran.empty()); // that slot is used
        trial.starts = false;
        trial.at(minutes(121));
        UPDRAFT_COMPARE(trial.results["cmd-1.20261220T140000Z"], std::string("failed/start"));
    }

    void anApproverWhoMayNoMoreEndsIt()
    {
        TaskRunnerTrial trial;

        trial.add();
        trial.trust = Trust();
        trial.at(minutes(61));
        UPDRAFT_COMPARE(trial.results["cmd-1.20261220T130000Z"], std::string("refused/certificate-ended"));
        REQUIRE(trial.tasks->holds("cmd-1"));
        trial.fleet.account("alex").may = { "command:install" };
        trial.trust = trial.fleet.trust();
        trial.at(minutes(121));
        UPDRAFT_COMPARE(trial.results["cmd-1"], std::string("refused/not-allowed"));
        REQUIRE(!trial.tasks->holds("cmd-1"));
        REQUIRE(trial.ran.empty());
    }

    void pausedAndStoppedByHand()
    {
        TaskRunnerTrial trial;

        trial.add();
        REQUIRE(trial.tasks->pause("cmd-1", true));
        REQUIRE(!trial.tasks->pause("cmd-1", true));
        trial.at(minutes(61));
        REQUIRE(trial.ran.empty());
        UPDRAFT_COMPARE(trial.results["cmd-1"], std::string("applied/task-paused"));
        REQUIRE(trial.tasks->pause("cmd-1", false));
        UPDRAFT_COMPARE(trial.results["cmd-1"], std::string("applied/scheduled"));
        REQUIRE(trial.tasks->stop("cmd-1"));
        REQUIRE(!trial.tasks->stop("cmd-1"));
        trial.at(minutes(121));
        REQUIRE(trial.ran.empty());
        UPDRAFT_COMPARE(trial.results["cmd-1"], std::string("applied/task-stopped"));
    }

    void aDamagedRecordRunsNothing()
    {
        TaskRunnerTrial trial;
        trial.saved = "[{\"id\":\"cmd-1\"}]";

        trial.again();
        trial.at(minutes(61));
        REQUIRE(trial.ran.empty());
        UPDRAFT_COMPARE(trial.saved, std::string("[{\"id\":\"cmd-1\"}]"));
    }

    void aMessageIsShownOnceSomebodySaysSo()
    {
        Messages messages;

        UPDRAFT_COMPARE(messages.add("cmd-1"), std::string());
        messages.again();

        const Json seen = MessageEndpoint::handle(*messages.keeper, "messages", {}).result["messages"];

        UPDRAFT_COMPARE(seen.size(), std::size_t(1));
        UPDRAFT_COMPARE(seen[0]["by"].asString(), std::string("Alex"));
        UPDRAFT_COMPARE(seen[0]["title"].asString(), std::string("Hello"));
        REQUIRE(seen[0]["urgent"].asBool());
        REQUIRE(messages.results.empty());

        for (const Json& bad : { Json(), Json().set("id", 5), Json().set("id", "cmd-2") })
        {
            REQUIRE(MessageEndpoint::handle(*messages.keeper, "messageShown", bad).failed());
        }

        REQUIRE(!MessageEndpoint::handle(*messages.keeper, "messageShown", Json().set("id", "cmd-1")).failed());
        UPDRAFT_COMPARE(messages.results["cmd-1"], std::string("applied/shown"));
        REQUIRE(messages.saved.empty());
        REQUIRE(MessageEndpoint::handle(*messages.keeper, "pause", {}).failed()); // nothing else
    }

    void aMessageNobodySawSaysSo()
    {
        Messages messages;

        for (std::size_t i = 0; i < MessageKeeper::kMost; ++i)
        {
            UPDRAFT_COMPARE(messages.add("cmd-" + std::to_string(i), hours(i + 1)), std::string());
        }

        UPDRAFT_COMPARE(messages.add("one-more"), std::string("too-many"));
        messages.now += hours(1);
        messages.keeper->look();
        UPDRAFT_COMPARE(messages.results.size(), std::size_t(1));
        UPDRAFT_COMPARE(messages.results["cmd-0"], std::string("failed/not-shown"));
        messages.saved = "damaged";
        messages.again();
        UPDRAFT_COMPARE(messages.keeper->view().size(), std::size_t(0));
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
