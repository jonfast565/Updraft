// Rollouts > Schedules of the Qt Quick console, against a real in-process fleet server: every script that runs by itself, how it
// went, and pausing, resuming and stopping it. UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "ScriptWorld.h"
#include "updraft/fleet_ui/SchedulesDesk.h"

#include <QJsonDocument>

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using test::QuickLook;
using test::ScriptWorld;
using Op = fleet::JobControl::Op;

namespace
{

struct Bench : ScriptWorld
{
    SchedulesDesk* d = nullptr;

    Bench()
        : d(desk()->rollouts()->schedules())
    {
        desk()->setPlace(ConsoleDesk::Rollouts);
        desk()->rollouts()->setView(RolloutsDesk::Schedules);
    }

    fleet::Command timed(const std::string& name, const std::string& rule = "every weekday at 09:00 and 17:00",
                         std::vector<std::string> machines = { kMac, kPc })
    {
        fleet::Command c = script("sh", "echo clean\n");
        c.machines = std::move(machines);
        c.schedule.emplace();
        c.schedule->name = name;
        c.schedule->kind = fleet::TaskSchedule::Kind::Rule;
        c.schedule->until = c.issued + std::chrono::days(60);
        c.schedule->rule = fleet::RuleTimes::make(rule, fleet::RuleTimes::dayOf(c.issued), c.issued, c.schedule->until);
        REQUIRE_MESSAGE(c.schedule->problem(c.issued).empty(), c.schedule->problem(c.issued));
        return c;
    }

    void says(const std::string& id, const char* machine, const char* outcome, const char* code) const
    {
        report(entry("command_result", id, machine).set("outcome", outcome).set("code", code).set("final", true));
    }

    QVariantMap act(Op op) const
    {
        for (const QVariant& a : d->acts())
        {
            if (a.toMap()["op"].toInt() == int(op))
            {
                return a.toMap();
            }
        }

        return {};
    }

    QString act(Op op, const char* what) const { return act(op)[what].toString(); }

    QString line(int row) const { return d->list()->rows().value(row).value("line").toString(); }

    QString fact(const char* key) const
    {
        const int row = d->facts()->rowOf(QLatin1String(key));
        return row < 0 ? QString() : d->facts()->rows()[row].value("value").toString();
    }

    static QString button(Op op) { return "scheduleAct" + QString::number(int(op)); }

    // The command that was sent last, as the server keeps it.
    Json newest() const
    {
        return (*Json::parse(
            test::Fetch::run("GET", base().toStdString() + "/admin/commands", "admin", "").body))["commands"][0];
    }
};

} // namespace

class TstSchedulesQuick
{
public:
    void allOfThemWithWhereTheyStand()
    {
        Bench b;
        UPDRAFT_TRY_COMPARE(b.d->state(), int(SchedulesDesk::Empty), 10000);
        b.look("schedules-0-empty");
        const std::string reports = b.quietly(b.timed("Reports")),
                          rare = b.quietly(b.timed("Rotate <b>logs</b>", "the last business day at 6pm"));
        UPDRAFT_TRY_COMPARE(b.d->list()->count(), 2, 15000);
        b.d->choose(QString::fromStdString(reports));
        UPDRAFT_COMPARE(b.d->status(), QString("Waiting for its machines"));
        REQUIRE_MESSAGE(b.d->note().startsWith("2 machines haven't answered. They can still take it until "),
                        qPrintable(b.d->note()));
        REQUIRE(!b.act(Op::Stop)["on"].toBool());

        for (const char* m : { ScriptWorld::kMac, ScriptWorld::kPc })
        {
            b.says(reports, m, "applied", "scheduled");
        }

        const auto slot = std::chrono::floor<std::chrono::seconds>(base::Time::now());
        const std::string run = fleet::TaskRun::id(reports, slot),
                          elsewhere = fleet::TaskRun::id(reports, slot - std::chrono::hours(1));

        b.scripts[{ run, ScriptWorld::kMac }] =
        {
            run,
            ScriptWorld::kMac,
            test::TestMachines::secretOf(b.server, ScriptWorld::kMac),
            {
                b.pair.publicKey
            },
            0
        };

        b.output(run, ScriptWorld::kMac, 1, "out", "clean\n");
        b.finish(run, ScriptWorld::kMac, 0);
        b.finish(elsewhere, ScriptWorld::kPc, 1);
        UPDRAFT_TRY_COMPARE(b.d->status(), QString("Active"), 15000);
        UPDRAFT_TRY_COMPARE(b.d->runs()->count(), 2, 15000);
        UPDRAFT_COMPARE(b.d->title(), QString("Reports"));
        UPDRAFT_COMPARE(b.d->caution(), QString("The latest run failed on 1 machine."));
        UPDRAFT_COMPARE(b.d->note(), QString());
        REQUIRE_MESSAGE(b.fact("times").contains("weekday at 09:00 and 17:00"), qPrintable(b.fact("times")));
        REQUIRE(b.fact("next").endsWith(", by each machine's clock"));
        UPDRAFT_COMPARE(b.fact("for"), QString("Build Mac, Front desk"));

        for (const char* key : { "last", "until" })
        {
            REQUIRE(!b.fact(key).isEmpty());
        }

        b.d->chooseRun(QString::fromStdString(run + "@" + ScriptWorld::kMac));
        UPDRAFT_TRY(QuickLook::text(b.w(), "output").contains("clean"), 10000);
        b.look("schedules-1-runs");
        b.d->setTab(SchedulesDesk::Machines);
        UPDRAFT_COMPARE(b.d->tabs()[1], QString("Machines (2)"));
        b.look("schedules-2-machines");
        b.type("scheduleSearch", "last business");
        UPDRAFT_COMPARE(b.d->list()->count(), 1);
        UPDRAFT_COMPARE(b.d->chosen(), QString::fromStdString(rare));
        UPDRAFT_COMPARE(QuickLook::text(b.w(), "scheduleTitle"), QString("Rotate <b>logs</b>")); // text, never markup
        b.type("scheduleSearch", "zzz");
        UPDRAFT_COMPARE(b.d->state(), int(SchedulesDesk::NoMatch));
        REQUIRE(QuickLook::item(b.w(), "noSchedules"));
    }

    void pausedResumedAndStopped()
    {
        Bench b;
        const std::string id = b.quietly(b.timed("Reports"));

        for (const char* m : { ScriptWorld::kMac, ScriptWorld::kPc })
        {
            b.says(id, m, "applied", "scheduled");
        }

        UPDRAFT_TRY(b.act(Op::Stop)["on"].toBool(), 15000);
        UPDRAFT_COMPARE(b.act(Op::Pause, "text"), QString::fromUtf8("Pause on 2…"));
        UPDRAFT_COMPARE(b.act(Op::Stop, "text"), QString::fromUtf8("Stop on 2…"));
        REQUIRE(!b.act(Op::Resume)["on"].toBool());
        UPDRAFT_COMPARE(b.act(Op::Resume, "why"), QString("It is paused on none of them."));
        REQUIRE(QuickLook::click(b.w(), Bench::button(Op::Pause)));
        UPDRAFT_TRY(QuickLook::item(b.w(), "approveSummary"), 5000);
        UPDRAFT_COMPARE(
            QuickLook::text(b.w(), "approveSummary"),
            QString::fromUtf8("Pause the schedule “Reports” on 2 machines. It stays paused until you resume it."));
        b.look("schedules-3-pause");
        REQUIRE(QuickLook::click(b.w(), "yes"));
        UPDRAFT_TRY_COMPARE(b.sent(), 2, 10000);
        UPDRAFT_COMPARE(b.newest()["subject"].asString(), "pause " + id);
        UPDRAFT_COMPARE(b.newest()["targets"]["machines"].size(), std::size_t(2));

        b.says(id, ScriptWorld::kPc, "applied", "task-paused");
        UPDRAFT_TRY_COMPARE(b.d->status(), QString("Paused on 1 of 2"), 15000);
        UPDRAFT_TRY(b.act(Op::Resume)["on"].toBool(), 15000);
        UPDRAFT_COMPARE(b.act(Op::Resume, "text"), QString("Resume on 1")); // undone with a click: not asked about
        b.d->setTab(SchedulesDesk::Machines);
        REQUIRE(QuickLook::click(b.w(), QString("tickScheduled-") + ScriptWorld::kPc));
        UPDRAFT_COMPARE(b.act(Op::Stop, "text"), QString::fromUtf8("Stop…")); // the ticked one alone
        REQUIRE(!b.act(Op::Pause)["on"].toBool());
        b.look("schedules-4-ticked");
        REQUIRE(QuickLook::click(b.w(), Bench::button(Op::Resume)));
        UPDRAFT_TRY_COMPARE(b.sent(), 3, 10000);
        UPDRAFT_COMPARE(b.newest()["targets"]["machines"].dump(), std::string("[\"") + ScriptWorld::kPc + "\"]");

        for (const char* m : { ScriptWorld::kMac, ScriptWorld::kPc })
        {
            b.says(id, m, "applied", "task-stopped");
        }

        UPDRAFT_TRY_COMPARE(b.d->list()->count(), 0, 15000); // stopped everywhere: not active, whatever its last day
        REQUIRE(QuickLook::click(b.w(), "showEnded"));
        UPDRAFT_TRY_COMPARE(b.d->status(), QString("Stopped"), 15000);
        UPDRAFT_TRY(b.d->machines()->count() == 2, 10000);

        for (const Op op : { Op::Pause, Op::Resume, Op::Stop })
        {
            REQUIRE(!b.act(op)["on"].toBool());
        }

        UPDRAFT_COMPARE(b.fact("next"), QString());
        UPDRAFT_COMPARE(b.d->note(), QString("It runs nowhere any more."));
        b.look("schedules-5-ended");
    }

    // The page of commands said "Done" of a script that ran for months more.
    void aCommandLeadsToItsSchedule()
    {
        Bench b;
        const std::string id = b.quietly(b.timed("Reports"));

        for (const char* m : { ScriptWorld::kMac, ScriptWorld::kPc })
        {
            b.says(id, m, "applied", "scheduled");
        }

        CommandsDesk* commands = b.desk()->rollouts()->commands();
        b.desk()->rollouts()->setView(RolloutsDesk::Commands);
        UPDRAFT_TRY((b.client.refresh(), commands->status() == "Scheduled"), 15000);
        const OutputFeed* feed = commands->output()->feed();
        UPDRAFT_TRY_COMPARE(feed->blank(), QString("Each run has its own output."), 10000);
        UPDRAFT_COMPARE(feed->sealNote(), QString()); // it prints nothing, so nothing of it is missing
        b.look("schedules-6-command");
        UPDRAFT_COMPARE(commands->output()->heading(), QString());

        // once it runs: the latest five, on whatever machines, each with what it printed
        const auto slot = std::chrono::floor<std::chrono::seconds>(base::Time::now());
        std::string newest;

        for (int i = 6; i >= 0; --i)
        {
            newest = fleet::TaskRun::id(id, slot - std::chrono::hours(i));

            b.scripts[{ newest, ScriptWorld::kMac }] =
            {
                newest,
                ScriptWorld::kMac,
                test::TestMachines::secretOf(b.server, ScriptWorld::kMac),
                {
                    b.pair.publicKey
                },
                0
            };

            b.output(newest, ScriptWorld::kMac, 1, "out", "run " + std::to_string(i) + "\n");
            b.finish(newest, ScriptWorld::kMac, i == 1 ? 1 : 0);
        }

        b.finish(newest, ScriptWorld::kPc, 0);
        CommandOutput* out = commands->output();
        UPDRAFT_TRY_COMPARE(out->machines()->count(), 6, 15000);
        UPDRAFT_COMPARE(out->heading(), QString("Latest runs"));
        out->choose(QString::fromStdString(newest + "@" + ScriptWorld::kMac));
        UPDRAFT_TRY_COMPARE(out->feed()->text(), QString("run 0\n"), 10000);
        REQUIRE(out->about().startsWith("Exit code 0"));
        b.look("schedules-6-runs");
        const auto& rows = out->machines()->rows();
        const auto failed = std::find_if(rows.begin(), rows.end(),
                                         [](const QVariantMap& r)
                                         {
                                             return r["line"].toString() == "Failed (exit)";
                                         });
        REQUIRE(failed != rows.end());
        const QString one = (*failed)["key"].toString();
        out->choose(one);
        UPDRAFT_TRY_COMPARE(out->feed()->text(), QString("run 1\n"), 10000);

        // runs that can't be asked for are no runs that never were: it says so, and the chosen one stays chosen
        test::TestMachines::hideSchedule(b.server, id, true);
        out->retry();
        UPDRAFT_TRY_COMPARE(out->state(), int(CommandOutput::Failed), 10000);
        REQUIRE(!out->words().isEmpty());
        test::TestMachines::hideSchedule(b.server, id, false);
        out->retry();
        UPDRAFT_TRY_COMPARE(out->machines()->count(), 6, 10000);
        UPDRAFT_COMPARE(out->chosen(), one);
        UPDRAFT_COMPARE(out->feed()->text(), QString("run 1\n"));
        REQUIRE(QuickLook::click(b.w(), "showSchedule"));
        UPDRAFT_COMPARE(b.desk()->rollouts()->view(), int(RolloutsDesk::Schedules));
        UPDRAFT_COMPARE(b.d->chosen(), QString::fromStdString(id));
        UPDRAFT_TRY_COMPARE(b.d->status(), QString("Active"), 10000);

        for (const char* m : { ScriptWorld::kMac, ScriptWorld::kPc })
        {
            b.says(id, m, "applied", "task-ended");
        }

        b.desk()->rollouts()->setView(RolloutsDesk::Commands);
        UPDRAFT_TRY((b.client.refresh(), commands->status() == "Done"), 15000);
    }

    // From the review of a script to the signed command, with the days in words.
    void aScriptGetsDaysInWords()
    {
        Bench b;
        b.core.scriptDesk()->offer(
            { b.script("bash", "echo clean\n").script, { false, {}, { ScriptWorld::kMac } }, 60, "clean.sh", {} });
        RunReview* r = b.desk()->review();
        UPDRAFT_TRY(QuickLook::item(b.w(), "when"), 10000);
        r->times()->setOn(true);
        r->times()->setKind(TimesForm::Words);
        QuickLook::settle();
        UPDRAFT_TRY(QuickLook::enabled(b.w(), "yes"), 5000);
        REQUIRE(QuickLook::item(b.w(), "nextRun"));
        b.look("schedules-8-form");
        QQuickItem* day = QuickLook::item(b.w(), "calendarDay");
        REQUIRE(day);
        REQUIRE(QuickLook::enabled(b.w(), "calendarOn"));
        REQUIRE(!QuickLook::enabled(b.w(), "calendarBack"));
        const QVariantList before = r->times()->months();
        REQUIRE(QuickLook::click(b.w(), "calendarOn"));
        UPDRAFT_COMPARE(r->times()->months()[0].toMap()["name"].toString(), before[1].toMap()["name"].toString());
        QTest::keyClick(b.w(), Qt::Key_Left); // the button still has the keyboard
        UPDRAFT_COMPARE(r->times()->months(), before);
        r->times()->setRule("every weekday");
        QuickLook::settle();
        REQUIRE(!r->whyNot().isEmpty());
        REQUIRE(!QuickLook::enabled(b.w(), "yes"));
        REQUIRE(!QuickLook::item(b.w(), "nextRun"));
        b.look("schedules-9-form-wrong");
        r->times()->setRule("every other Friday at 22:00 and 23:30");
        UPDRAFT_TRY(QuickLook::enabled(b.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(b.w(), "yes"));
        UPDRAFT_TRY_COMPARE(b.sent(), 1, 10000);
        UPDRAFT_COMPARE(b.newest()["schedule"]["kind"].asString(), std::string("rule"));
        UPDRAFT_COMPARE(b.newest()["schedule"]["rule"].asString(),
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
        Bench b;
        b.quietly(b.timed("Reports"));
        UPDRAFT_TRY_COMPARE(b.d->list()->count(), 1, 15000);
        b.owned.reset();
        b.d->retry();
        UPDRAFT_TRY(QuickLook::text(b.w(), "stale").startsWith("Not updated since "), 20000);
        UPDRAFT_COMPARE(b.d->list()->count(), 1);
        b.look("schedules-7-old");
        b.d->empty();
        b.d->retry();
        UPDRAFT_TRY_COMPARE(b.d->state(), int(SchedulesDesk::Failed), 20000);
    }
};

UPDRAFT_CASE(TstSchedulesQuick, allOfThemWithWhereTheyStand)
UPDRAFT_CASE(TstSchedulesQuick, pausedResumedAndStopped)
UPDRAFT_CASE(TstSchedulesQuick, aCommandLeadsToItsSchedule)
UPDRAFT_CASE(TstSchedulesQuick, aScriptGetsDaysInWords)
UPDRAFT_CASE(TstSchedulesQuick, whatItSaysOfEach)
UPDRAFT_CASE(TstSchedulesQuick, whatWasThereStaysAndSaysHowOldItIs)
