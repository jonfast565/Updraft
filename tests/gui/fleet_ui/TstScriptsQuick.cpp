// The Scripts page of the Qt Quick console, the output of a command on the Rollouts page and saving what a machine sent
// back, against a real in-process fleet server. UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "Refresher.h"
#include "ScriptWorld.h"
#include "support/TestAdmin.h"
#include "updraft/bundle/BundleMaker.h"
#include "updraft/console_core/ApprovedScripts.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/fleet/TaskRun.h"
#include "updraft/fleet_forms/JobControls.h"

#include <QBuffer>
#include <QVariant>

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using fleet::CommandAction;
using test::QuickLook;
using test::ScriptWorld;
using O = QJsonObject;

namespace
{

const std::string kBash =
    "#!/bin/bash\n# free some space\nset -e\nCACHE=\"$HOME/Library/Caches\"\nif [ -d \"$CACHE\" ]; then\n  echo \"cleaning $CACHE\"\nfi\nexit 0\n";

const std::string kPowershell =
    "<# restart the spooler #>\n$svc = Get-Service -Name 'Spooler'\nif ($svc.Status -ne 'Running') { Restart-Service $svc -Force }\nexit 1\n";

QVariantMap act(const ScriptsDesk* d, fleet::JobControl::Op op)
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

}

class TstScriptsQuick
{
public:
    void thePageShowsTheScriptTheOutputAndWhoseTextItIs()
    {
        ScriptWorld world;
        ScriptsDesk* desk = world.desk()->scripts();

        world.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(desk->state(), int(ScriptsDesk::Empty), 10000);
        REQUIRE(QuickLook::item(world.w(), "noScripts"));
        world.look("scripts-0-empty");

        fleet::Command mine = world.script("bash", kBash);
        mine.script.args = { "--all", "two words" };

        mine.script.checks =
        {
            {
                "ok",
                fleet::ScriptCheck::Kind::ExitCode,
                "0",
                {}
            },
            {
                "log",
                fleet::ScriptCheck::Kind::FileExists,
                "/var/log/clean.log",
                {}
            }
        };

        const std::string here = world.fromHere(mine);
        fleet::Command other = world.script("powershell", kPowershell, ScriptWorld::kPc);

        other.script.checks =
        {
            {
                "ok",
                fleet::ScriptCheck::Kind::ExitCode,
                "0",
                {}
            }
        };

        const std::string quietly = world.quietly(other);
        auto install = world.command(CommandAction::Packages, ScriptWorld::kMac);
        install.packages.op = fleet::Packages::Op::Install;

        install.packages.packages =
        {
            {
                "htop",
                ""
            }
        };

        const std::string packages = world.quietly(install);

        world.output(here, ScriptWorld::kMac, 1, "out", "cleaning /Users/build/Library/Caches\n");
        world.finish(here, ScriptWorld::kMac, 0, *Json::parse(R"([{"name":"ok","pass":true}])"));
        QThread::msleep(1100); // later ones are listed first
        world.output(quietly, ScriptWorld::kPc, 1, "err", "Restart-Service : Cannot find <b>any</b> service\n");
        world.finish(quietly, ScriptWorld::kPc, 1, *Json::parse(R"([{"name":"ok","pass":false}])"));
        world.state(packages, ScriptWorld::kMac, "applied", "queued");

        UPDRAFT_TRY_COMPARE(desk->list()->count(), 2, 15000);
        UPDRAFT_COMPARE(desk->list()->rows()[0].value("text").toString(), QString("Front desk"));
        UPDRAFT_COMPARE(desk->list()->rows()[0].value("line").toString(), QString::fromUtf8("Failed (exit) · Script"));
        UPDRAFT_COMPARE(desk->list()->rows()[1].value("line").toString(), QString::fromUtf8("Passed · Script"));
        desk->choose(QString::fromStdString(quietly + "/" + ScriptWorld::kPc));
        UPDRAFT_TRY(desk->script().contains("Restart-Service"), 10000);
        REQUIRE(desk->source().contains("cannot verify"));
        UPDRAFT_COMPARE(desk->language(), QString("powershell"));
        REQUIRE(QuickLook::text(world.w(), "scriptText").contains("Get-Service"));
        world.look("scripts-1-script");
        desk->setTab(ScriptsDesk::Output);
        UPDRAFT_TRY(QuickLook::text(world.w(), "output").contains("<b>any</b>"), 10000); // text, never markup
        world.look("scripts-2-output");

        // this console signed it: it vouches for the text, and what was not reported is not passed
        REQUIRE(QuickLook::click(world.w(), "script-" + QString::fromStdString(here + "/" + ScriptWorld::kMac)));
        UPDRAFT_TRY(desk->script().contains("CACHE"), 10000);
        REQUIRE(desk->source().contains("Approved by this console"));
        REQUIRE(desk->settings().contains("--all \"two words\""));
        UPDRAFT_COMPARE(desk->fingerprint().size(), qsizetype(64));
        desk->setTab(ScriptsDesk::Checks);
        UPDRAFT_COMPARE(desk->checks()->rows()[0].value("result").toString(), QString("Passed"));
        UPDRAFT_COMPARE(desk->checks()->rows()[1].value("result").toString(), QString("Not known"));
        world.look("scripts-3-checks");
        desk->setTab(ScriptsDesk::Script);
        world.look("scripts-4-mine");

        // the server's copy is never believed over what this console signed
        const O tampered
        {
            {
                "script",
                O{ { "interpreter", "bash" }, { "body", "rm -rf /\n" } }
            }
        };

        desk->showScript(tampered, ApprovedScripts::Entry
        {
            "bash",
            QString::fromStdString(kBash)
        });
        REQUIRE(desk->source().contains("differs"));
        REQUIRE(desk->script().contains("CACHE"));

        const O gone
        {
            {
                "removed",
                O{ { "at", "2026-12-21T12:00:00Z" }, { "reason", "age" }, { "days", 60 } }
            },
            {
                "script",
                QJsonValue()
            }
        };

        desk->showScript(gone, std::nullopt);
        UPDRAFT_COMPARE(desk->noScript(), QString("The command was removed after 60 days."));
        desk->showScript({ { "sealed", O{} }, { "script", QJsonValue() } }, std::nullopt);
        REQUIRE(desk->locked());
        REQUIRE(QuickLook::item(world.w(), "scriptSeal"));
        REQUIRE(QuickLook::item(world.w(), "openScriptKey"));

        // the rest of the work, and one machine's
        REQUIRE(QuickLook::click(world.w(), "choice1"));
        UPDRAFT_COMPARE(desk->list()->count(), 3);
        world.desk()->machines()->open(ScriptWorld::kPc);
        world.desk()->showPastScripts();
        UPDRAFT_TRY_COMPARE(desk->list()->count(), 1, 10000);
        UPDRAFT_COMPARE(desk->machines().value(desk->machine()), QString("Front desk"));
        desk->clearFilters();
        UPDRAFT_TRY_COMPARE(desk->list()->count(), 3, 10000);
    }

    // By the name of its file, which stays on this computer.
    void aScriptIsKnownByItsName()
    {
        ScriptWorld world;
        const QString kept = world.dir.filePath("own/script-names.json");

        world.core.scriptNames().keepIn(kept);

        const std::string mine = world.quietly(world.script("sh", "exit 0\n"));
        const std::string other = world.quietly(world.script("sh", "exit 1\n", ScriptWorld::kPc));

        world.core.scriptNames().remember(QString::fromStdString(mine), "clean\nup.sh");
        world.finish(mine, ScriptWorld::kMac, 0);
        world.finish(other, ScriptWorld::kPc, 1);

        ScriptsDesk* desk = world.desk()->scripts();

        world.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(desk->list()->count(), 2, 10000);
        world.look("scripts-9-names");
        world.type("scriptSearch", "passed clean");
        UPDRAFT_COMPARE(desk->list()->count(), 1);
        UPDRAFT_COMPARE(desk->list()->rows()[0].value("line").toString(),
                        QString::fromUtf8("Passed · Script: clean up.sh"));
        UPDRAFT_COMPARE(desk->name(), QString("Script: clean up.sh on Build Mac"));
        world.type("scriptSearch", "zzz");
        UPDRAFT_COMPARE(desk->state(), int(ScriptsDesk::NoMatch));
        desk->clearFilters();
        UPDRAFT_COMPARE(desk->list()->count(), 2);
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.desk()->rollouts()->commands()->list()->count(), 2, 10000);

        QStringList commands;

        for (const QVariantMap& r : world.desk()->rollouts()->commands()->list()->rows())
        {
            commands << r.value("text").toString();
        }

        commands.sort();
        UPDRAFT_COMPARE(commands, QStringList({ "Run a script", "Script: clean up.sh" }));

        ScriptNames again;

        again.keepIn(kept);
        UPDRAFT_COMPARE(again.of(QString::fromStdString(mine)), QString("clean up.sh"));
        UPDRAFT_COMPARE(again.of(QString::fromStdString(other)), QString());
#ifndef Q_OS_WIN
        UPDRAFT_COMPARE(int(QFile::permissions(kept) & 0x0077), 0);
#endif

        for (int i = 0; i < ScriptNames::kMost + 5; ++i)
        {
            again.remember(QString::number(i), "x");
        }

        UPDRAFT_COMPARE(again.of("4"), QString()); // the oldest go
        UPDRAFT_COMPARE(again.of("5"), QString("x"));
    }

    void jobsAreStoppedAndPausedTogether()
    {
        using Op = fleet::JobControl::Op;
        ScriptWorld world;
        ScriptsDesk* desk = world.desk()->scripts();
        const std::string quietly = world.quietly(world.script("sh", "sleep 600\n"));
        const std::string text = world.quietly(world.script("sh", "sleep 601\n"));
        const std::string otherQuietly = world.quietly(world.script("sh", "exit 0\n"));

        world.state(quietly, ScriptWorld::kMac, "applied", "started");
        world.state(text, ScriptWorld::kMac, "applied", "started");
        world.finish(otherQuietly, ScriptWorld::kMac, 0);
        world.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(desk->list()->count(), 3, 10000);

        const auto key = [](const std::string& command)
        {
            return QString::fromStdString(command + "/" + ScriptWorld::kMac);
        };

        desk->choose(key(otherQuietly));
        REQUIRE(!act(desk, Op::Stop)["on"].toBool());
        UPDRAFT_COMPARE(desk->actsNote(), QString("It has ended."));
        desk->choose(key(quietly));
        UPDRAFT_COMPARE(act(desk, Op::Stop)["text"].toString(), QString::fromUtf8("Stop…"));
        UPDRAFT_COMPARE(act(desk, Op::Pause)["text"].toString(),
                        QString("Pause")); // undone with a click: not asked about
        REQUIRE(!act(desk, Op::Resume)["on"].toBool());
        desk->chooseAll();
        UPDRAFT_COMPARE(act(desk, Op::Stop)["text"].toString(), QString::fromUtf8("Stop 2 of 3…"));
        UPDRAFT_COMPARE(desk->name(), QString("3 jobs"));
        world.look("scripts-5-several");
        REQUIRE(QuickLook::click(world.w(), "scriptAct" + QString::number(int(Op::Stop))));
        UPDRAFT_TRY(QuickLook::item(world.w(), "approveSummary"), 5000);
        REQUIRE(QuickLook::text(world.w(), "approveSummary").contains("Build Mac"));
        REQUIRE(QuickLook::click(world.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(world.w(), "approveSummary"), 5000);
        UPDRAFT_COMPARE(world.sent(), 3); // nothing was signed

        // a poll keeps what is chosen; Shift chooses up to a row, a box one more
        desk->choose(key(quietly));
        desk->toggle(key(otherQuietly));
        world.state(text, ScriptWorld::kMac, "applied", "paused");

        const auto matches = [](const QVariantMap& r)
        {
            return r.value("line").toString().startsWith("Paused");
        };

        UPDRAFT_TRY(std::any_of(desk->list()->rows().begin(), desk->list()->rows().end(), matches), 15000);
        UPDRAFT_COMPARE(desk->chosen(), 2);
        desk->choose(desk->list()->rows()[0].value("key").toString());
        desk->extendTo(desk->list()->rows()[2].value("key").toString());
        UPDRAFT_COMPARE(desk->chosen(), 3);
        desk->choose(key(text));
        REQUIRE(act(desk, Op::Resume)["on"].toBool());
        REQUIRE(!act(desk, Op::Pause)["on"].toBool());
        UPDRAFT_TRY(desk->feed()->note().startsWith("Paused"), 10000);
        REQUIRE(QuickLook::click(world.w(), "scriptAct" + QString::number(int(Op::Resume))));
        UPDRAFT_TRY_COMPARE(world.sent(), 4, 10000);
    }

    // What can't be asked for is not shown as if it were how things are.
    // What was there stays, and says that it is old; what never came is not shown as nothing.
    void aFailedFetchSaysHowOldTheListIs()
    {
        auto world = std::make_unique<ScriptWorld>();
        ScriptsDesk* desk = world->desk()->scripts();
        const std::string quietly = world->quietly(world->script("sh", "echo hi\n"));

        world->finish(quietly, ScriptWorld::kMac, 0);

        const std::string text = world->quietly(world->script("sh", "echo ho\n", ScriptWorld::kPc));

        world->finish(text, ScriptWorld::kPc, 0);
        world->desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(desk->list()->count(), 2, 10000);
        desk->chooseAll();
        REQUIRE(!QuickLook::item(world->w(), "stale"));
        world->owned.reset();
        desk->retry();
        UPDRAFT_TRY(QuickLook::text(world->w(), "stale").startsWith("Not updated since "), 20000);
        UPDRAFT_COMPARE(desk->list()->count(), 2);
        UPDRAFT_COMPARE(desk->chosen(), 2);
        REQUIRE(QuickLook::enabled(world->w(), "staleRetry"));
        world->look("scripts-6-old");
        desk->setSearch("Front"); // a job out of sight is not stopped along with the others
        UPDRAFT_COMPARE(desk->chosen(), 1);
        UPDRAFT_COMPARE(desk->cursor(), desk->list()->rows()[0].value("key").toString());
        desk->setSearch({});
        desk->chooseAll();
        desk->setSearch("zzz");
        UPDRAFT_COMPARE(desk->chosen(), 0);
        UPDRAFT_COMPARE(desk->state(), int(ScriptsDesk::NoMatch));
        desk->setSearch({});
        desk->showMachines({ ScriptWorld::kPc }); // of which nothing is known
        UPDRAFT_TRY_COMPARE(desk->state(), int(ScriptsDesk::Failed), 20000);
        UPDRAFT_COMPARE(desk->stale(), QString());
        UPDRAFT_COMPARE(desk->list()->count(), 0);
        REQUIRE(QuickLook::item(world->w(), "noScripts"));
        world->look("scripts-6-failed");
    }

    void aCommandsOutputIsOnTheRolloutsPage()
    {
        ScriptWorld world;
        fleet::Command command = world.script("sh", "apt-get install -y nginx\n", "");
        const std::string id = world.quietly(command);

        world.state(id, ScriptWorld::kMac, "applied", "started");
        world.output(id, ScriptWorld::kMac, 1, "out", "Reading package lists...\nSetting up nginx (1.24.0)\n");
        world.output(id, ScriptWorld::kMac, 2, "err", "debconf: unable to initialize frontend\n");
        world.finish(id, ScriptWorld::kPc, 3);
        world.desk()->setPlace(ConsoleDesk::Rollouts);
        world.desk()->rollouts()->setView(RolloutsDesk::Commands);

        CommandOutput* output = world.desk()->rollouts()->commands()->output();

        UPDRAFT_TRY((test::Refresher::again(world.client), output->machines()->count() == 2), 15000);
        output->choose(ScriptWorld::kMac);
        UPDRAFT_TRY(output->feed()->text().contains("debconf"), 10000);
        REQUIRE(QuickLook::text(world.w(), "output").startsWith("Reading package lists"));
        REQUIRE(output->feed()->note().startsWith("Running"));
        world.look("scripts-7-command-output");
        world.output(id, ScriptWorld::kMac, 3, "out", "done\n");
        world.finish(id, ScriptWorld::kMac, 0,
                     *Json::parse(R"([{"name":"ok","pass":true},{"name":"nginx","pass":false}])"));
        UPDRAFT_TRY(output->feed()->text().endsWith("done\n") && output->feed()->note().isEmpty(), 15000);
        UPDRAFT_TRY(output->about().contains("1 of 2 passed: nginx failed"), 10000);
        output->choose(ScriptWorld::kPc);
        UPDRAFT_COMPARE(output->about(), QString("Exit code 3"));
        UPDRAFT_TRY_COMPARE(output->feed()->blank(), QString("It printed nothing."), 10000);
        REQUIRE(!CommandOutput::has("pause"));

        for (const char* a : { "run-script", "install", "collect", "fetch", "netboot", "packages", "vm" })
        {
            REQUIRE(CommandOutput::has(a));
        }

        // a refusal carries only a code: the console says it in words
        const O unsupported
        {
            {
                "action",
                "vm"
            },
            {
                "outcome",
                "refused"
            },
            {
                "code",
                "snapshots-unsupported"
            },
            {
                "final",
                true
            }
        };

        output->feed()->setJob(unsupported);
        REQUIRE(output->feed()->note().contains("work on VMware Fusion, libvirt and Proxmox VE only"));
    }

    void aScriptIsSentAgainOnlyThroughItsReview()
    {
        ScriptWorld world;
        fleet::Command command = world.script("bash", kBash, "");
        command.script.args = { "--all" };

        world.fromHere(command);
        world.desk()->setPlace(ConsoleDesk::Rollouts);
        world.desk()->rollouts()->setView(RolloutsDesk::Commands);

        CommandsDesk* commands = world.desk()->rollouts()->commands();

        UPDRAFT_TRY((test::Refresher::again(world.client), commands->list()->count() == 1), 10000);

        RunReview* review = world.desk()->review();

        const auto shown = [&world]
        {
            const QObject* object = world.w()->findChild<QObject*>("runSheet");

            return object && object->property("opened").toBool();
        };

        const auto ask = [&]
        {
            UPDRAFT_TRY(QuickLook::enabled(world.w(), "sendAgain"), 5000);
            REQUIRE(QuickLook::click(world.w(), "sendAgain"));
            UPDRAFT_TRY(shown(), 10000);
        };

        ask();
        REQUIRE(!world.desk()->inEditor()); // asked here: no editor opens for it
        REQUIRE(!world.made->editor()->made());
        UPDRAFT_COMPARE(review->fingerprint(), code_edit::ScriptText::fingerprint(QByteArray::fromStdString(kBash)));
        UPDRAFT_COMPARE(review->facts().last().toMap()["value"].toString(),
                        QString("Build Mac, Front desk")); // everyone it is encrypted for
        REQUIRE((!review->counts() && !review->leaveOut()));
        world.look("scripts-9-again");
        QTest::keyClick(world.w(), Qt::Key_Return);
        REQUIRE(shown());
        REQUIRE(QuickLook::click(world.w(), "no"));
        test::Wait::wait(300);
        UPDRAFT_COMPARE(world.sent(), 1);
        ask();
        UPDRAFT_COMPARE(world.sent(), 1);
        UPDRAFT_TRY(QuickLook::enabled(world.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(world.sent(), 2, 10000);
        REQUIRE(!world.made->editor()->made());
        UPDRAFT_TRY((test::Refresher::again(world.client), commands->list()->count() == 2), 10000);

        const auto again = world.core.sender()->approvedScripts().find(world.core.scriptDesk()->lastCommand());

        REQUIRE((again && again->whole));
        UPDRAFT_COMPARE(again->whole->body, kBash);
        UPDRAFT_COMPARE(again->whole->args, command.script.args);
    }

    // Scheduled in the review, then seen as a task and its runs, paused and stopped.
    // A draft of an AI client: read in full, sealed and signed by a person, and then it doesn't wait any more.
    void aDraftedScriptIsApprovedOnce()
    {
        ScriptWorld world;
        const Json draft =
            Json()
                .set("command",
                     *Json::parse(
                         R"({"action":"run-script","script":{"interpreter":"sh","body":"echo drafted"},"machines":[")" +
                         std::string(ScriptWorld::kMac) + R"("]})"))
                .set("reason", "To see");

        const auto call = [&](const char* method, const std::string& path, const std::string& body)
        {
            return test::Fetch::run(method, world.base().toStdString() + path, ::updraft::test::TestAdmin::kToken,
                                    body);
        };

        const auto posted = call("POST", "/admin/drafts", draft.dump());

        REQUIRE_MESSAGE(posted.status == 200, posted.body);

        const std::string id = (*Json::parse(posted.body))["id"].asString();
        CommandsDesk* desk = world.desk()->rollouts()->commands();

        world.desk()->setPlace(ConsoleDesk::Rollouts);
        world.desk()->rollouts()->setView(RolloutsDesk::Waiting);
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(desk->waiting()->count(), 1, 10000);
        desk->chooseWaiting(QString::fromStdString(id));
        REQUIRE(QuickLook::click(world.w(), "approveDraft"));

        const auto shown = [&world]
        {
            const QObject* object = world.w()->findChild<QObject*>("runSheet");

            return object && object->property("opened").toBool();
        };

        UPDRAFT_TRY(shown() && QuickLook::enabled(world.w(), "yes"), 10000);
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE((*Json::parse(call("GET", "/admin/drafts/" + id, "").body))["state"].asString(),
                            std::string("sent"), 10000);
        UPDRAFT_TRY_COMPARE(desk->waiting()->count(), 0, 10000);

        const std::string sent = call("GET", "/admin/commands", "").body;

        REQUIRE_MESSAGE((sent.find("echo drafted") == std::string::npos), sent); // sealed on this computer

        const auto odd = call(
            "POST", "/admin/drafts",
            R"({"reason":"Now","command":{"action":"run-script","override_window":true,"script":{"interpreter":"sh","body":"x"},"all":true}})");

        REQUIRE_MESSAGE((odd.status == 400 && odd.body.find("maintenance window") != std::string::npos), odd.body);
    }

    void aScriptGetsTimesOfItsOwn()
    {
        ScriptWorld world;

        world.core.scriptDesk()->offer(
            { world.script("bash", kBash).script, { false, {}, { ScriptWorld::kMac } }, 60, "clean.sh", {} });

        RunReview* review = world.desk()->review();

        UPDRAFT_TRY(QuickLook::item(world.w(), "when"), 10000);
        REQUIRE(!QuickLook::item(world.w(), "taskName"));
        UPDRAFT_COMPARE(review->verb(), QString("Approve and run"));
        review->times()->setOn(true);
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "taskName"), QString("clean.sh"));
        UPDRAFT_COMPARE(review->verb(), QString("Approve and schedule"));
        world.type("taskTime", "3");
        REQUIRE(!review->whyNot().isEmpty());
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.look("scripts-10-schedule-wrong");
        world.type("taskTime", "04:15");
        world.type("taskName", "Clean up");
        review->times()->toggleDay(0);
        world.look("scripts-11-schedule");
        UPDRAFT_TRY(QuickLook::enabled(world.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY_COMPARE(world.sent(), 1, 10000);
        UPDRAFT_TRY(!world.core.scriptDesk()->lastCommand().isEmpty(), 10000);

        const std::string task = world.core.scriptDesk()->lastCommand().toStdString();
        const auto approvedHere = world.core.sender()->approvedScripts().find(QString::fromStdString(task));

        REQUIRE(approvedHere);

        const auto say = [&](const std::string& id, const char* outcome, const char* code)
        {
            world.report(ScriptWorld::entry("command_result", id, ScriptWorld::kMac)
                             .set("outcome", outcome)
                             .set("code", code)
                             .set("final", true));
        };

        say(task, "applied", "scheduled");
        QThread::msleep(1100);
        world.finish(fleet::TaskRun::id(task, base::Time::now()), ScriptWorld::kMac, 0);

        ScriptsDesk* desk = world.desk()->scripts();

        world.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(desk->list()->count(), 2, 15000);
        UPDRAFT_COMPARE(desk->list()->rows()[0].value("line").toString(), QString::fromUtf8("Passed · Clean up"));
        UPDRAFT_COMPARE(desk->list()->rows()[1].value("line").toString(), QString::fromUtf8("Scheduled · Clean up"));
        REQUIRE(!act(desk, fleet::JobControl::Op::Stop)["on"].toBool()); // the run is over
        desk->choose(desk->list()->rows()[1].value("key").toString());

        using Op = fleet::JobControl::Op;

        REQUIRE((act(desk, Op::Stop)["on"].toBool() && act(desk, Op::Pause)["on"].toBool() &&
                 !act(desk, Op::Resume)["on"].toBool()));
        world.look("scripts-12-task");
        say(task, "applied", "task-paused");
        UPDRAFT_TRY(act(desk, Op::Resume)["on"].toBool(), 15000);
        UPDRAFT_COMPARE(desk->status(), QString("Schedule paused"));
        say(task, "applied", "task-stopped");
        UPDRAFT_TRY(!act(desk, Op::Stop)["on"].toBool(), 15000);
    }

    void collectedFilesAreSavedAndPicturesShown()
    {
        ScriptWorld world(ScriptWorld::options(), false);
        QImage screen(320, 200, QImage::Format_RGB32);

        screen.fill(Qt::darkBlue);

        QByteArray png;
        QBuffer buffer(&png);

        REQUIRE((buffer.open(QIODevice::WriteOnly) && screen.save(&buffer, "PNG")));

        fleet::Command command = world.command(CommandAction::Collect, ScriptWorld::kMac);
        command.collect.names = { "app" };
        const std::string id = world.quietly(command);

        const auto made = [&](const std::string& name, const std::string& data)
        {
            bundle::BundleMaker::Options options;
            options.command = id;
            options.machine = ScriptWorld::kMac;
            options.maxSealed = 100000;
            options.readers = { world.pair.publicKey };

            options.sign = [&world](std::string_view t)
            {
                return Signature::make(DocumentKind::Output, t,
                                       test::TestMachines::secretOf(world.server, ScriptWorld::kMac))
                    ->signature;
            };

            options.whole["vm-screens"][name] = data;

            const auto currentMade = bundle::BundleMaker::make({ { "vm-screens" } }, options);

            REQUIRE_MESSAGE(currentMade.ok(), currentMade.code);
            return base::Crypto::toBase64(currentMade.sealed);
        };

        const std::string files = made("lab01.png", png.toStdString());

        world.state(id, ScriptWorld::kMac, "applied", "started");
        world.output(id, ScriptWorld::kMac, 1, "out", "vm-screens: 1 file, 1 KiB\n");
        world.output(id, ScriptWorld::kMac, 2, "file", files);
        world.desk()->setPlace(ConsoleDesk::Rollouts);
        world.desk()->rollouts()->setView(RolloutsDesk::Commands);

        OutputFeed* feed = world.desk()->rollouts()->commands()->output()->feed();

        UPDRAFT_TRY((test::Refresher::again(world.client), feed->text().contains("vm-screens")), 15000);
        REQUIRE(!QuickLook::item(world.w(), "saveFiles")); // not before all of it is here
        world.finish(id, ScriptWorld::kMac, 0);
        UPDRAFT_TRY(QuickLook::item(world.w(), "saveFiles"), 15000);
        REQUIRE(!QuickLook::text(world.w(), "output").contains(QString::fromStdString(files.substr(0, 20))));
        REQUIRE(QuickLook::click(world.w(), "saveFiles"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "filesPath"), 5000);

        FilesDesk* desk = world.desk()->files();

        REQUIRE(!QuickLook::enabled(world.w(), "yes")); // no key yet
        desk->setPath(QString::fromStdString(world.path("publisher.key")));
        UPDRAFT_COMPARE(desk->pathProblem(), QString("There is already a file with that name."));
        desk->setPath(world.dir.filePath("nowhere/files.tar"));
        UPDRAFT_COMPARE(desk->pathProblem(), QString("There is no such folder."));

        const QString target = world.dir.filePath("files.tar");

        desk->setPath(target);
        REQUIRE(base::Fs::writeFileAtomic(world.path("other.key"), base::Crypto::toBase64(world.stranger.secretKey)));
        desk->key()->use(QString::fromStdString(world.path("other.key")));
        desk->key()->setRemember(false);
        REQUIRE(QuickLook::click(world.w(), "yes"));
        REQUIRE(!desk->problem().isEmpty()); // not the one that signed it
        desk->key()->use(QString::fromStdString(world.path("publisher.key")));
        UPDRAFT_COMPARE(desk->problem(), QString());
        REQUIRE(QuickLook::click(world.w(), "showPictures"));
        UPDRAFT_COMPARE(desk->pictures(), QStringList{ "lab01" });
        UPDRAFT_COMPARE(desk->image().size(), QSize(320, 200));
        world.look("scripts-8-files");
        REQUIRE(QuickLook::click(world.w(), "yes"));
        UPDRAFT_TRY(!QuickLook::item(world.w(), "filesPath"), 5000);
        REQUIRE(QFileInfo::exists(target));
#ifndef Q_OS_WIN
        UPDRAFT_COMPARE(int(QFile::permissions(target) & 0x0077), 0);
#endif
        REQUIRE(world.said.last().startsWith("Saved to "));
        desk->ask(
        {
            QString::fromStdString(id), ScriptWorld::kMac, QByteArray::fromStdString(made("bad.png", "<svg/>")),
            world.client.machineKeys(ScriptWorld::kMac)
        },
                  true);
        desk->key()->use(QString::fromStdString(world.path("publisher.key")));
        desk->showPictures();
        REQUIRE((desk->pictures().isEmpty() && desk->problem().contains("no picture")));

        const QByteArray sealed = QByteArray::fromStdString(files);

        desk->ask({ QString::fromStdString(id), ScriptWorld::kMac, sealed, {} }, true); // whose key it is, nobody said
        UPDRAFT_TRY(QuickLook::text(world.w(), "filesDoubt").contains("may not have sent these"), 5000);
        desk->ask({ QString::fromStdString(id), ScriptWorld::kMac, sealed, { world.stranger.publicKey } }, true);
        UPDRAFT_COMPARE(desk->doubt(), QString());
    }
};

UPDRAFT_CASE(TstScriptsQuick, thePageShowsTheScriptTheOutputAndWhoseTextItIs)
UPDRAFT_CASE(TstScriptsQuick, aScriptIsKnownByItsName)
UPDRAFT_CASE(TstScriptsQuick, jobsAreStoppedAndPausedTogether)
UPDRAFT_CASE(TstScriptsQuick, aFailedFetchSaysHowOldTheListIs)
UPDRAFT_CASE(TstScriptsQuick, aCommandsOutputIsOnTheRolloutsPage)
UPDRAFT_CASE(TstScriptsQuick, aScriptIsSentAgainOnlyThroughItsReview)
UPDRAFT_CASE(TstScriptsQuick, aDraftedScriptIsApprovedOnce)
UPDRAFT_CASE(TstScriptsQuick, aScriptGetsTimesOfItsOwn)
UPDRAFT_CASE(TstScriptsQuick, collectedFilesAreSavedAndPicturesShown)
