#include "../support/QtTestUtil.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/ui/AgentHelper.h"
#include "updraft/ui_style/BackgroundJob.h"
#include "updraft/ui_style/Working.h"

#include <QSignalSpy>

#include <atomic>

using namespace updraft;
using ui_style::Working;

class TstWorking
{
public:
    // Two things at once are one: it is over with the last of them.
    void untilTheLastHasEnded()
    {
        Working* const working = Working::instance();
        const QSignalSpy changes(working, &Working::changed);

        Working::Mark one = working->begin();
        Working::Mark two = working->begin();

        REQUIRE(working->on());
        one.reset();
        REQUIRE(working->on());
        two.reset();
        REQUIRE(!working->on());
        UPDRAFT_COMPARE(changes.size(), 2);
    }

    void whatATimerDoesIsNotShown()
    {
        Working* const working = Working::instance();
        Working::Mark asked;

        {
            const Working::Quiet quiet;

            asked = working->begin();
        }

        REQUIRE(!working->on());
        asked = working->begin();
        REQUIRE(working->on());
        asked.reset();
        REQUIRE(!working->on());
    }

    void aJobShowsWhileItRuns()
    {
        std::atomic<bool> go = false;
        ui_style::BackgroundJob job;

        const auto work = [&go]() -> std::function<void()>
        {
            go.wait(false);
            return {};
        };

        REQUIRE(job.start(work));
        REQUIRE(Working::instance()->on());
        go = true;
        go.notify_all();
        UPDRAFT_TRY(!Working::instance()->on(), 5000);
    }

    void savingShowsUntilTheAgentAnswered()
    {
        std::atomic<bool> go = false;
        bool answered = false;

        const auto run = [&go](const ui::AgentHelper::Job&)
        {
            go.wait(false);

            return ui::AgentHelper::Result
            {
                .ok = true
            };
        };

        const auto then = [&answered](const ui::AgentHelper::Result& r)
        {
            answered = r.ok;
        };

        ui::AgentHelper::start(run, {}, then);
        REQUIRE((Working::instance()->on() && !answered));
        go = true;
        go.notify_all();
        UPDRAFT_TRY(answered && !Working::instance()->on(), 5000);
    }
};

UPDRAFT_CASE(TstWorking, savingShowsUntilTheAgentAnswered)
UPDRAFT_CASE(TstWorking, untilTheLastHasEnded)
UPDRAFT_CASE(TstWorking, whatATimerDoesIsNotShown)
UPDRAFT_CASE(TstWorking, aJobShowsWhileItRuns)
