// Rollouts > Schedules of the Qt Quick console, against a real in-process fleet server: every script that runs by
// itself, how it went, and pausing, resuming and stopping it. UPDRAFT_SCREENSHOTS=<dir> saves the views in light and
// dark mode.
#include "Refresher.h"
#include "SchedulesQuickBench.h"
#include "ScriptWorld.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/fleet/TaskRun.h"
#include "updraft/fleet_ui/SchedulesDesk.h"
#include "updraft/quick_style/PaneSizes.h"

#include <QJsonDocument>

using namespace updraft;
using namespace updraft::fleet_ui;
using test::QuickLook;
using test::ScriptWorld;
using Op = fleet::JobControl::Op;

class TstSchedulesQuick
{
public:
    void allOfThemWithWhereTheyStand()
    {
        SchedulesQuickBench bench;

        UPDRAFT_TRY_COMPARE(bench.d->state(), int(SchedulesDesk::Empty), 10000);
        bench.look("schedules-0-empty");

        const std::string reports = bench.quietly(bench.timed("Reports"));
        const std::string rare = bench.quietly(bench.timed("Rotate <b>logs</b>", "the last business day at 6pm"));

        UPDRAFT_TRY_COMPARE(bench.d->list()->count(), 2, 15000);
        bench.d->choose(QString::fromStdString(reports));
        UPDRAFT_COMPARE(bench.d->status(), QString("Waiting for its machines"));
        REQUIRE_MESSAGE(bench.d->note().startsWith("2 machines haven't answered. They can still take it until "),
                        qPrintable(bench.d->note()));
        REQUIRE(!bench.act(Op::Stop)["on"].toBool());

        for (const char* m : { ScriptWorld::kMac, ScriptWorld::kPc })
        {
            bench.says(reports, m, "applied", "scheduled");
        }

        const auto slot = std::chrono::floor<std::chrono::seconds>(base::Time::now());
        const std::string run = fleet::TaskRun::id(reports, slot);
        const std::string elsewhere = fleet::TaskRun::id(reports, slot - std::chrono::hours(1));

        bench.scripts[{ run, ScriptWorld::kMac }] =
        {
            run,
            ScriptWorld::kMac,
            test::TestMachines::secretOf(bench.server, ScriptWorld::kMac),
            {
                bench.pair.publicKey
            },
            0
        };

        bench.output(run, ScriptWorld::kMac, 1, "out", "clean\n");
        bench.finish(run, ScriptWorld::kMac, 0);
        bench.finish(elsewhere, ScriptWorld::kPc, 1);
        UPDRAFT_TRY_COMPARE(bench.d->status(), QString("Active"), 15000);
        UPDRAFT_TRY_COMPARE(bench.d->runs()->count(), 2, 15000);
        UPDRAFT_COMPARE(bench.d->title(), QString("Reports"));
        UPDRAFT_COMPARE(bench.d->caution(), QString("The latest run failed on 1 machine."));
        UPDRAFT_COMPARE(bench.d->note(), QString());
        REQUIRE_MESSAGE(bench.fact("times").contains("weekday at 09:00 and 17:00"), qPrintable(bench.fact("times")));
        REQUIRE(bench.fact("next").endsWith(", by each machine's clock"));
        UPDRAFT_COMPARE(bench.fact("for"), QString("Build Mac, Front desk"));

        for (const char* key : { "last", "until" })
        {
            REQUIRE(!bench.fact(key).isEmpty());
        }

        bench.d->chooseRun(QString::fromStdString(run + "@" + ScriptWorld::kMac));
        UPDRAFT_TRY(QuickLook::text(bench.w(), "output").contains("clean"), 10000);
        bench.look("schedules-1-runs");

        const qreal room = QuickLook::item(bench.w(), "scheduleRuns")->height();

        QuickLook::pull(bench.w(), "scheduleEdge", { 0, -80 }); // what is above scrolls, the runs get its room
        UPDRAFT_COMPARE(qRound(QuickLook::item(bench.w(), "scheduleRuns")->height() - room), 80);
        bench.look("schedules-1-runs-higher");
        quick_style::PaneSizes::instance()->reset("schedule-facts");
        bench.d->setTab(SchedulesDesk::Machines);
        UPDRAFT_COMPARE(bench.d->tabs()[1], QString("Machines (2)"));
        bench.look("schedules-2-machines");
        bench.type("scheduleSearch", "last business");
        UPDRAFT_COMPARE(bench.d->list()->count(), 1);
        UPDRAFT_COMPARE(bench.d->chosen(), QString::fromStdString(rare));
        UPDRAFT_COMPARE(QuickLook::text(bench.w(), "scheduleTitle"),
                        QString("Rotate <b>logs</b>")); // text, never markup
        bench.type("scheduleSearch", "zzz");
        UPDRAFT_COMPARE(bench.d->state(), int(SchedulesDesk::NoMatch));
        REQUIRE(QuickLook::item(bench.w(), "noSchedules"));
    }

    void pausedResumedAndStopped()
    {
        SchedulesQuickBench bench;
        const std::string id = bench.quietly(bench.timed("Reports"));

        for (const char* m : { ScriptWorld::kMac, ScriptWorld::kPc })
        {
            bench.says(id, m, "applied", "scheduled");
        }

        UPDRAFT_TRY(bench.act(Op::Stop)["on"].toBool(), 15000);
        UPDRAFT_COMPARE(bench.act(Op::Pause, "text"), QString::fromUtf8("Pause on 2…"));
        UPDRAFT_COMPARE(bench.act(Op::Stop, "text"), QString::fromUtf8("Stop on 2…"));
        REQUIRE(!bench.act(Op::Resume)["on"].toBool());
        UPDRAFT_COMPARE(bench.act(Op::Resume, "why"), QString("It is paused on none of them."));
        REQUIRE(QuickLook::click(bench.w(), SchedulesQuickBench::button(Op::Pause)));
        UPDRAFT_TRY(QuickLook::item(bench.w(), "approveSummary"), 5000);
        UPDRAFT_COMPARE(
            QuickLook::text(bench.w(), "approveSummary"),
            QString::fromUtf8("Pause the schedule “Reports” on 2 machines. It stays paused until you resume it."));
        bench.look("schedules-3-pause");
        REQUIRE(QuickLook::click(bench.w(), "yes"));
        UPDRAFT_TRY_COMPARE(bench.sent(), 2, 10000);
        UPDRAFT_COMPARE(bench.newest()["subject"].asString(), "pause " + id);
        UPDRAFT_COMPARE(bench.newest()["targets"]["machines"].size(), std::size_t(2));

        bench.says(id, ScriptWorld::kPc, "applied", "task-paused");
        UPDRAFT_TRY_COMPARE(bench.d->status(), QString("Paused on 1 of 2"), 15000);
        UPDRAFT_TRY(bench.act(Op::Resume)["on"].toBool(), 15000);
        UPDRAFT_COMPARE(bench.act(Op::Resume, "text"), QString("Resume on 1")); // undone with a click: not asked about
        bench.d->setTab(SchedulesDesk::Machines);
        REQUIRE(QuickLook::click(bench.w(), QString("tickScheduled-") + ScriptWorld::kPc));
        UPDRAFT_COMPARE(bench.act(Op::Stop, "text"), QString::fromUtf8("Stop…")); // the ticked one alone
        REQUIRE(!bench.act(Op::Pause)["on"].toBool());
        bench.look("schedules-4-ticked");
        REQUIRE(QuickLook::click(bench.w(), SchedulesQuickBench::button(Op::Resume)));
        UPDRAFT_TRY_COMPARE(bench.sent(), 3, 10000);
        UPDRAFT_COMPARE(bench.newest()["targets"]["machines"].dump(), std::string("[\"") + ScriptWorld::kPc + "\"]");

        for (const char* m : { ScriptWorld::kMac, ScriptWorld::kPc })
        {
            bench.says(id, m, "applied", "task-stopped");
        }

        UPDRAFT_TRY_COMPARE(bench.d->list()->count(), 0,
                            15000); // stopped everywhere: not active, whatever its last day
        REQUIRE(QuickLook::click(bench.w(), "showEnded"));
        UPDRAFT_TRY_COMPARE(bench.d->status(), QString("Stopped"), 15000);
        UPDRAFT_TRY(bench.d->machines()->count() == 2, 10000);

        for (const Op op : { Op::Pause, Op::Resume, Op::Stop })
        {
            REQUIRE(!bench.act(op)["on"].toBool());
        }

        UPDRAFT_COMPARE(bench.fact("next"), QString());
        UPDRAFT_COMPARE(bench.d->note(), QString("It runs nowhere any more."));
        bench.look("schedules-5-ended");
    }

    // The page of commands said "Done" of a script that ran for months more.
    void aCommandLeadsToItsSchedule()
    {
        SchedulesQuickBench bench;
        const std::string id = bench.quietly(bench.timed("Reports"));

        for (const char* m : { ScriptWorld::kMac, ScriptWorld::kPc })
        {
            bench.says(id, m, "applied", "scheduled");
        }

        CommandsDesk* commands = bench.desk()->rollouts()->commands();

        bench.desk()->rollouts()->setView(RolloutsDesk::Commands);
        UPDRAFT_TRY((test::Refresher::again(bench.client), commands->status() == "Scheduled"), 15000);

        const OutputFeed* feed = commands->output()->feed();

        UPDRAFT_TRY_COMPARE(feed->blank(), QString("Each run has its own output."), 10000);
        UPDRAFT_COMPARE(feed->sealNote(), QString()); // it prints nothing, so nothing of it is missing
        bench.look("schedules-6-command");
        UPDRAFT_COMPARE(commands->output()->heading(), QString());

        // once it runs: the latest five, on whatever machines, each with what it printed
        const auto slot = std::chrono::floor<std::chrono::seconds>(base::Time::now());
        std::string newest;

        for (int i = 6; i >= 0; --i)
        {
            newest = fleet::TaskRun::id(id, slot - std::chrono::hours(i));

            bench.scripts[{ newest, ScriptWorld::kMac }] =
            {
                newest,
                ScriptWorld::kMac,
                test::TestMachines::secretOf(bench.server,
                                             ScriptWorld::kMac),
                {
                    bench.pair.publicKey
                },
                0
            };

            bench.output(newest, ScriptWorld::kMac, 1, "out", "run " + std::to_string(i) + "\n");
            bench.finish(newest, ScriptWorld::kMac, i == 1 ? 1 : 0);
        }

        bench.finish(newest, ScriptWorld::kPc, 0);

        CommandOutput* out = commands->output();

        UPDRAFT_TRY_COMPARE(out->machines()->count(), 6, 15000);
        UPDRAFT_COMPARE(out->heading(), QString("Latest runs"));
        out->choose(QString::fromStdString(newest + "@" + ScriptWorld::kMac));
        UPDRAFT_TRY_COMPARE(out->feed()->text(), QString("run 0\n"), 10000);
        REQUIRE(out->about().startsWith("Exit code 0"));
        bench.look("schedules-6-runs");

        const auto& rows = out->machines()->rows();

        const auto matches = [](const QVariantMap& r)
        {
            return r["line"].toString() == "Failed (exit)";
        };

        const auto failed = std::ranges::find_if(rows, matches);

        REQUIRE(failed != rows.end());

        const QString one = (*failed)["key"].toString();

        out->choose(one);
        UPDRAFT_TRY_COMPARE(out->feed()->text(), QString("run 1\n"), 10000);

        // runs that can't be asked for are no runs that never were: it says so, and the chosen one stays chosen
        test::TestMachines::hideSchedule(bench.server, id, true);
        out->retry();
        UPDRAFT_TRY_COMPARE(out->state(), int(CommandOutput::Failed), 10000);
        REQUIRE(!out->words().isEmpty());
        test::TestMachines::hideSchedule(bench.server, id, false);
        out->retry();
        UPDRAFT_TRY_COMPARE(out->machines()->count(), 6, 10000);
        UPDRAFT_COMPARE(out->chosen(), one);
        UPDRAFT_COMPARE(out->feed()->text(), QString("run 1\n"));
        REQUIRE(QuickLook::click(bench.w(), "showSchedule"));
        UPDRAFT_COMPARE(bench.desk()->rollouts()->view(), int(RolloutsDesk::Schedules));
        UPDRAFT_COMPARE(bench.d->chosen(), QString::fromStdString(id));
        UPDRAFT_TRY_COMPARE(bench.d->status(), QString("Active"), 10000);

        for (const char* m : { ScriptWorld::kMac, ScriptWorld::kPc })
        {
            bench.says(id, m, "applied", "task-ended");
        }

        bench.desk()->rollouts()->setView(RolloutsDesk::Commands);
        UPDRAFT_TRY((test::Refresher::again(bench.client), commands->status() == "Done"), 15000);
    }

    // From the review of a script to the signed command, with the days in words.
    void aScriptGetsDaysInWords()
    {
        SchedulesQuickBench bench;

        bench.core.scriptDesk()->offer(
            { bench.script("bash", "echo clean\n").script, { false, {}, { ScriptWorld::kMac } }, 60, "clean.sh", {} });

        RunReview* review = bench.desk()->review();

        UPDRAFT_TRY(QuickLook::item(bench.w(), "when"), 10000);
        review->times()->setOn(true);
        review->times()->setKind(TimesForm::Words);
        QuickLook::settle();
        UPDRAFT_TRY(QuickLook::enabled(bench.w(), "yes"), 5000);
        REQUIRE(QuickLook::item(bench.w(), "nextRun"));
        bench.look("schedules-8-form");

        QQuickItem* day = QuickLook::item(bench.w(), "calendarDay");

        REQUIRE(day);
        REQUIRE(QuickLook::enabled(bench.w(), "calendarOn"));
        REQUIRE(!QuickLook::enabled(bench.w(), "calendarBack"));

        const QVariantList before = review->times()->months();

        REQUIRE(QuickLook::click(bench.w(), "calendarOn"));
        UPDRAFT_COMPARE(review->times()->months()[0].toMap()["name"].toString(), before[1].toMap()["name"].toString());
        QTest::keyClick(bench.w(), Qt::Key_Left); // the button still has the keyboard
        UPDRAFT_COMPARE(review->times()->months(), before);
        review->times()->setRule("every weekday");
        QuickLook::settle();
        REQUIRE(!review->whyNot().isEmpty());
        REQUIRE(!QuickLook::enabled(bench.w(), "yes"));
        REQUIRE(!QuickLook::item(bench.w(), "nextRun"));
        bench.look("schedules-9-form-wrong");
        review->times()->setRule("every other Friday at 22:00 and 23:30");
        UPDRAFT_TRY(QuickLook::enabled(bench.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(bench.w(), "yes"));
        UPDRAFT_TRY_COMPARE(bench.sent(), 1, 10000);
        UPDRAFT_COMPARE(bench.newest()["schedule"]["kind"].asString(), std::string("rule"));
        UPDRAFT_COMPARE(bench.newest()["schedule"]["rule"].asString(),
                        std::string("every other Friday at 22:00 and 23:30"));
    }

    void whatItSaysOfEach()
    {
        const auto of = [](const char* json)
        {
            return SchedulesDesk::stateOf(QJsonDocument::fromJson(json).object());
        };

        UPDRAFT_COMPARE(of(R"({"active":true,"machines":{"paused":2}})").text, QString("Paused"));
        UPDRAFT_COMPARE(of(R"({"active":false,"machines":{"refused":2}})").text, QString("Refused"));
        REQUIRE(of(R"({"active":false,"machines":{"refused":2}})").tone == ui_style::Tone::Danger);
        UPDRAFT_COMPARE(of(R"({"active":false,"machines":{"stopped":1,"ended":1}})").text, QString("Ended"));
        UPDRAFT_COMPARE(of(R"({"active":false,"machines":{"scheduled":3}})").text,
                        QString("Ended")); // past its last day
        UPDRAFT_COMPARE(of(R"({"active":false,"machines":{"silent":3}})").text, QString("No machine took it"));
    }

    void whatWasThereStaysAndSaysHowOldItIs()
    {
        SchedulesQuickBench bench;

        bench.quietly(bench.timed("Reports"));
        UPDRAFT_TRY_COMPARE(bench.d->list()->count(), 1, 15000);
        bench.owned.reset();
        bench.d->retry();
        UPDRAFT_TRY(QuickLook::text(bench.w(), "stale").startsWith("Not updated since "), 20000);
        UPDRAFT_COMPARE(bench.d->list()->count(), 1);
        bench.look("schedules-7-old");
        bench.d->empty();
        bench.d->retry();
        UPDRAFT_TRY_COMPARE(bench.d->state(), int(SchedulesDesk::Failed), 20000);
    }
};

UPDRAFT_CASE(TstSchedulesQuick, allOfThemWithWhereTheyStand)
UPDRAFT_CASE(TstSchedulesQuick, pausedResumedAndStopped)
UPDRAFT_CASE(TstSchedulesQuick, aCommandLeadsToItsSchedule)
UPDRAFT_CASE(TstSchedulesQuick, aScriptGetsDaysInWords)
UPDRAFT_CASE(TstSchedulesQuick, whatItSaysOfEach)
UPDRAFT_CASE(TstSchedulesQuick, whatWasThereStaysAndSaysHowOldItIs)
