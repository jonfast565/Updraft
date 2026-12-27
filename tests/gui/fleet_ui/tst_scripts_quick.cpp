// The Scripts page of the Qt Quick console, the output of a command on the Rollouts page and saving what a machine sent
// back, against a real in-process fleet server. UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "ScriptWorld.h"
#include "updraft/bundle/BundleMaker.h"
#include "updraft/fleet_ui/JobControls.h"
#include "updraft/fleet_ui/ApprovedScripts.h"

#include <QBuffer>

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

} // namespace

class TstScriptsQuick
{
public:
    void thePageShowsTheScriptTheOutputAndWhoseTextItIs()
    {
        ScriptWorld w;
        ScriptsDesk* d = w.desk()->scripts();
        w.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(d->state(), int(ScriptsDesk::Empty), 10000);
        REQUIRE(QuickLook::item(w.w(), "noScripts"));
        w.look("scripts-0-empty");

        fleet::Command mine = w.script("bash", kBash);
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

        const std::string a = w.fromHere(mine);
        fleet::Command other = w.script("powershell", kPowershell, ScriptWorld::kPc);

        other.script.checks =
        {
            {
                "ok",
                fleet::ScriptCheck::Kind::ExitCode,
                "0",
                {}
            }
        };

        const std::string b = w.quietly(other);
        const std::string packages = w.quietly(
            [&]
            {
                auto c = w.command(CommandAction::Packages, ScriptWorld::kMac);
                c.packages.op = fleet::Packages::Op::Install;

                c.packages.packages =
                {
                    {
                        "htop",
                        ""
                    }
                };

                return c;
            }());
        w.output(a, ScriptWorld::kMac, 1, "out", "cleaning /Users/build/Library/Caches\n");
        w.finish(a, ScriptWorld::kMac, 0, *Json::parse(R"([{"name":"ok","pass":true}])"));
        QThread::msleep(1100); // later ones are listed first
        w.output(b, ScriptWorld::kPc, 1, "err", "Restart-Service : Cannot find <b>any</b> service\n");
        w.finish(b, ScriptWorld::kPc, 1, *Json::parse(R"([{"name":"ok","pass":false}])"));
        w.state(packages, ScriptWorld::kMac, "applied", "queued");

        UPDRAFT_TRY_COMPARE(d->list()->count(), 2, 15000);
        UPDRAFT_COMPARE(d->list()->rows()[0].value("text").toString(), QString("Front desk"));
        UPDRAFT_COMPARE(d->list()->rows()[0].value("line").toString(), QString::fromUtf8("Failed (exit) · Script"));
        UPDRAFT_COMPARE(d->list()->rows()[1].value("line").toString(), QString::fromUtf8("Passed · Script"));
        d->choose(QString::fromStdString(b + "/" + ScriptWorld::kPc));
        UPDRAFT_TRY(d->script().contains("Restart-Service"), 10000);
        REQUIRE(d->source().contains("cannot verify"));
        UPDRAFT_COMPARE(d->language(), QString("powershell"));
        REQUIRE(QuickLook::text(w.w(), "scriptText").contains("Get-Service"));
        w.look("scripts-1-script");
        d->setTab(ScriptsDesk::Output);
        UPDRAFT_TRY(QuickLook::text(w.w(), "output").contains("<b>any</b>"), 10000); // text, never markup
        w.look("scripts-2-output");

        // this console signed it: it vouches for the text, and what was not reported is not passed
        REQUIRE(QuickLook::click(w.w(), "script-" + QString::fromStdString(a + "/" + ScriptWorld::kMac)));
        UPDRAFT_TRY(d->script().contains("CACHE"), 10000);
        REQUIRE(d->source().contains("Approved by this console"));
        REQUIRE(d->settings().contains("--all \"two words\""));
        UPDRAFT_COMPARE(d->fingerprint().size(), qsizetype(64));
        d->setTab(ScriptsDesk::Checks);
        UPDRAFT_COMPARE(d->checks()->rows()[0].value("result").toString(), QString("Passed"));
        UPDRAFT_COMPARE(d->checks()->rows()[1].value("result").toString(), QString("Not known"));
        w.look("scripts-3-checks");
        d->setTab(ScriptsDesk::Script);
        w.look("scripts-4-mine");

        // the server's copy is never believed over what this console signed
        const O tampered
        {
            {
                "script",
                O{ { "interpreter", "bash" }, { "body", "rm -rf /\n" } }
            }
        };

        d->showScript(tampered, ApprovedScripts::Entry
        {
            "bash",
            QString::fromStdString(kBash)
        });
        REQUIRE(d->source().contains("differs"));
        REQUIRE(d->script().contains("CACHE"));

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

        d->showScript(gone, std::nullopt);
        UPDRAFT_COMPARE(d->noScript(), QString("The command was removed after 60 days."));
        d->showScript({ { "sealed", O{} }, { "script", QJsonValue() } }, std::nullopt);
        REQUIRE(d->locked());
        REQUIRE(QuickLook::item(w.w(), "scriptSeal"));
        REQUIRE(QuickLook::item(w.w(), "openScriptKey"));

        // the rest of the work, and one machine's
        REQUIRE(QuickLook::click(w.w(), "choice1"));
        UPDRAFT_COMPARE(d->list()->count(), 3);
        w.desk()->machines()->open(ScriptWorld::kPc);
        w.desk()->showPastScripts();
        UPDRAFT_TRY_COMPARE(d->list()->count(), 1, 10000);
        UPDRAFT_COMPARE(d->machines().value(d->machine()), QString("Front desk"));
        d->clearFilters();
        UPDRAFT_TRY_COMPARE(d->list()->count(), 3, 10000);
    }

    // By the name of its file, which stays on this computer.
    void aScriptIsKnownByItsName()
    {
        ScriptWorld w;
        const QString kept = w.dir.filePath("own/script-names.json");
        w.core.scriptNames().keepIn(kept);
        const std::string mine = w.quietly(w.script("sh", "exit 0\n")),
                          other = w.quietly(w.script("sh", "exit 1\n", ScriptWorld::kPc));
        w.core.scriptNames().remember(QString::fromStdString(mine), "clean\nup.sh");
        w.finish(mine, ScriptWorld::kMac, 0);
        w.finish(other, ScriptWorld::kPc, 1);
        ScriptsDesk* d = w.desk()->scripts();
        w.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(d->list()->count(), 2, 10000);
        w.look("scripts-9-names");
        w.type("scriptSearch", "passed clean");
        UPDRAFT_COMPARE(d->list()->count(), 1);
        UPDRAFT_COMPARE(d->list()->rows()[0].value("line").toString(),
                        QString::fromUtf8("Passed · Script: clean up.sh"));
        UPDRAFT_COMPARE(d->name(), QString("Script: clean up.sh on Build Mac"));
        w.type("scriptSearch", "zzz");
        UPDRAFT_COMPARE(d->state(), int(ScriptsDesk::NoMatch));
        d->clearFilters();
        UPDRAFT_COMPARE(d->list()->count(), 2);
        w.client.refresh();
        UPDRAFT_TRY_COMPARE(w.desk()->rollouts()->commands()->list()->count(), 2, 10000);
        QStringList commands;

        for (const QVariantMap& r : w.desk()->rollouts()->commands()->list()->rows())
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
        ScriptWorld w;
        ScriptsDesk* d = w.desk()->scripts();
        const std::string a = w.quietly(w.script("sh", "sleep 600\n")), b = w.quietly(w.script("sh", "sleep 601\n")),
                          c = w.quietly(w.script("sh", "exit 0\n"));
        w.state(a, ScriptWorld::kMac, "applied", "started");
        w.state(b, ScriptWorld::kMac, "applied", "started");
        w.finish(c, ScriptWorld::kMac, 0);
        w.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(d->list()->count(), 3, 10000);
        const auto key = [](const std::string& command)
        {
            return QString::fromStdString(command + "/" + ScriptWorld::kMac);
        };

        d->choose(key(c));
        REQUIRE(!act(d, Op::Stop)["on"].toBool());
        UPDRAFT_COMPARE(d->actsNote(), QString("It has ended."));
        d->choose(key(a));
        UPDRAFT_COMPARE(act(d, Op::Stop)["text"].toString(), QString::fromUtf8("Stop…"));
        UPDRAFT_COMPARE(act(d, Op::Pause)["text"].toString(), QString("Pause")); // undone with a click: not asked about
        REQUIRE(!act(d, Op::Resume)["on"].toBool());
        d->chooseAll();
        UPDRAFT_COMPARE(act(d, Op::Stop)["text"].toString(), QString::fromUtf8("Stop 2 of 3…"));
        UPDRAFT_COMPARE(d->name(), QString("3 jobs"));
        w.look("scripts-5-several");
        REQUIRE(QuickLook::click(w.w(), "scriptAct" + QString::number(int(Op::Stop))));
        UPDRAFT_TRY(QuickLook::item(w.w(), "approveSummary"), 5000);
        REQUIRE(QuickLook::text(w.w(), "approveSummary").contains("Build Mac"));
        REQUIRE(QuickLook::click(w.w(), "no"));
        UPDRAFT_TRY(!QuickLook::item(w.w(), "approveSummary"), 5000);
        UPDRAFT_COMPARE(w.sent(), 3); // nothing was signed

        // a poll keeps what is chosen; Shift chooses up to a row, a box one more
        d->choose(key(a));
        d->toggle(key(c));
        w.state(b, ScriptWorld::kMac, "applied", "paused");
        UPDRAFT_TRY(std::any_of(d->list()->rows().begin(), d->list()->rows().end(),
                                [](const QVariantMap& r)
                                {
                                    return r.value("line").toString().startsWith("Paused");
                                }),
                    15000);
        UPDRAFT_COMPARE(d->chosen(), 2);
        d->choose(d->list()->rows()[0].value("key").toString());
        d->extendTo(d->list()->rows()[2].value("key").toString());
        UPDRAFT_COMPARE(d->chosen(), 3);
        d->choose(key(b));
        REQUIRE(act(d, Op::Resume)["on"].toBool());
        REQUIRE(!act(d, Op::Pause)["on"].toBool());
        UPDRAFT_TRY(d->feed()->note().startsWith("Paused"), 10000);
        REQUIRE(QuickLook::click(w.w(), "scriptAct" + QString::number(int(Op::Resume))));
        UPDRAFT_TRY_COMPARE(w.sent(), 4, 10000);
    }

    // What can't be asked for is not shown as if it were how things are.
    // What was there stays, and says that it is old; what never came is not shown as nothing.
    void aFailedFetchSaysHowOldTheListIs()
    {
        auto w = std::make_unique<ScriptWorld>();
        ScriptsDesk* d = w->desk()->scripts();
        const std::string a = w->quietly(w->script("sh", "echo hi\n"));
        w->finish(a, ScriptWorld::kMac, 0);
        const std::string b = w->quietly(w->script("sh", "echo ho\n", ScriptWorld::kPc));
        w->finish(b, ScriptWorld::kPc, 0);
        w->desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(d->list()->count(), 2, 10000);
        d->chooseAll();
        REQUIRE(!QuickLook::item(w->w(), "stale"));
        w->owned.reset();
        d->retry();
        UPDRAFT_TRY(QuickLook::text(w->w(), "stale").startsWith("Not updated since "), 20000);
        UPDRAFT_COMPARE(d->list()->count(), 2);
        UPDRAFT_COMPARE(d->chosen(), 2);
        REQUIRE(QuickLook::enabled(w->w(), "staleRetry"));
        w->look("scripts-6-old");
        d->setSearch("Front"); // a job out of sight is not stopped along with the others
        UPDRAFT_COMPARE(d->chosen(), 1);
        UPDRAFT_COMPARE(d->cursor(), d->list()->rows()[0].value("key").toString());
        d->setSearch({});
        d->chooseAll();
        d->setSearch("zzz");
        UPDRAFT_COMPARE(d->chosen(), 0);
        UPDRAFT_COMPARE(d->state(), int(ScriptsDesk::NoMatch));
        d->setSearch({});
        d->showMachine(ScriptWorld::kPc); // of which nothing is known
        UPDRAFT_TRY_COMPARE(d->state(), int(ScriptsDesk::Failed), 20000);
        UPDRAFT_COMPARE(d->stale(), QString());
        UPDRAFT_COMPARE(d->list()->count(), 0);
        REQUIRE(QuickLook::item(w->w(), "noScripts"));
        w->look("scripts-6-failed");
    }

    void aCommandsOutputIsOnTheRolloutsPage()
    {
        ScriptWorld w;
        fleet::Command c = w.script("sh", "apt-get install -y nginx\n", "");
        const std::string id = w.quietly(c);
        w.state(id, ScriptWorld::kMac, "applied", "started");
        w.output(id, ScriptWorld::kMac, 1, "out", "Reading package lists...\nSetting up nginx (1.24.0)\n");
        w.output(id, ScriptWorld::kMac, 2, "err", "debconf: unable to initialize frontend\n");
        w.finish(id, ScriptWorld::kPc, 3);
        w.desk()->setPlace(ConsoleDesk::Rollouts);
        w.desk()->rollouts()->setView(RolloutsDesk::Commands);
        CommandOutput* o = w.desk()->rollouts()->commands()->output();
        UPDRAFT_TRY((w.client.refresh(), o->machines()->count() == 2), 15000);
        o->choose(ScriptWorld::kMac);
        UPDRAFT_TRY(o->feed()->text().contains("debconf"), 10000);
        REQUIRE(QuickLook::text(w.w(), "output").startsWith("Reading package lists"));
        REQUIRE(o->feed()->note().startsWith("Running"));
        w.look("scripts-7-command-output");
        w.output(id, ScriptWorld::kMac, 3, "out", "done\n");
        w.finish(id, ScriptWorld::kMac, 0,
                 *Json::parse(R"([{"name":"ok","pass":true},{"name":"nginx","pass":false}])"));
        UPDRAFT_TRY(o->feed()->text().endsWith("done\n") && o->feed()->note().isEmpty(), 15000);
        UPDRAFT_TRY(o->about().contains("1 of 2 passed: nginx failed"), 10000);
        o->choose(ScriptWorld::kPc);
        UPDRAFT_COMPARE(o->about(), QString("Exit code 3"));
        UPDRAFT_TRY_COMPARE(o->feed()->blank(), QString("It printed nothing."), 10000);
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

        o->feed()->setJob(unsupported);
        REQUIRE(o->feed()->note().contains("work on VMware Fusion and libvirt only"));
    }

    void aScriptIsSentAgainOnlyThroughItsReview()
    {
        ScriptWorld w;
        fleet::Command c = w.script("bash", kBash, "");
        c.script.args = { "--all" };
        w.fromHere(c);
        w.desk()->setPlace(ConsoleDesk::Rollouts);
        w.desk()->rollouts()->setView(RolloutsDesk::Commands);
        CommandsDesk* commands = w.desk()->rollouts()->commands();
        UPDRAFT_TRY((w.client.refresh(), commands->list()->count() == 1), 10000);
        RunReview* r = w.desk()->review();
        const auto shown = [&w]
        {
            const QObject* s = w.w()->findChild<QObject*>("runSheet");
            return s && s->property("opened").toBool();
        };

        const auto ask = [&]
        {
            UPDRAFT_TRY(QuickLook::enabled(w.w(), "sendAgain"), 5000);
            REQUIRE(QuickLook::click(w.w(), "sendAgain"));
            UPDRAFT_TRY(shown(), 10000);
        };

        ask();
        REQUIRE(!w.desk()->inEditor()); // asked here: no editor opens for it
        REQUIRE(!w.made->editor()->made());
        UPDRAFT_COMPARE(r->fingerprint(), code_edit::ScriptText::fingerprint(QByteArray::fromStdString(kBash)));
        UPDRAFT_COMPARE(r->facts().last().toMap()["value"].toString(),
                        QString("Build Mac, Front desk")); // everyone it is encrypted for
        REQUIRE((!r->counts() && !r->leaveOut()));
        w.look("scripts-9-again");
        QTest::keyClick(w.w(), Qt::Key_Return);
        REQUIRE(shown());
        REQUIRE(QuickLook::click(w.w(), "no"));
        test::Wait::wait(300);
        UPDRAFT_COMPARE(w.sent(), 1);
        ask();
        UPDRAFT_COMPARE(w.sent(), 1);
        UPDRAFT_TRY(QuickLook::enabled(w.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY_COMPARE(w.sent(), 2, 10000);
        REQUIRE(!w.made->editor()->made());
        UPDRAFT_TRY((w.client.refresh(), commands->list()->count() == 2), 10000);
        const auto again = w.core.approvedScripts().find(w.core.scriptDesk()->lastCommand());
        REQUIRE((again && again->whole));
        UPDRAFT_COMPARE(again->whole->body, kBash);
        UPDRAFT_COMPARE(again->whole->args, c.script.args);
    }

    // Scheduled in the review, then seen as a task and its runs, paused and stopped.
    // A draft of an AI client: read in full, sealed and signed by a person, and then it doesn't wait any more.
    void aDraftedScriptIsApprovedOnce()
    {
        ScriptWorld w;
        const Json draft =
            Json()
                .set("command",
                     *Json::parse(
                         R"({"action":"run-script","script":{"interpreter":"sh","body":"echo drafted"},"machines":[")" +
                         std::string(ScriptWorld::kMac) + R"("]})"))
                .set("reason", "To see");
        const auto call = [&](const char* method, const std::string& path, const std::string& body)
        {
            return test::Fetch::run(method, w.base().toStdString() + path, "admin", body);
        };

        const auto posted = call("POST", "/admin/drafts", draft.dump());
        REQUIRE_MESSAGE(posted.status == 200, posted.body);
        const std::string id = (*Json::parse(posted.body))["id"].asString();
        CommandsDesk* d = w.desk()->rollouts()->commands();
        w.desk()->setPlace(ConsoleDesk::Rollouts);
        w.desk()->rollouts()->setView(RolloutsDesk::Waiting);
        w.client.refresh();
        UPDRAFT_TRY_COMPARE(d->waiting()->count(), 1, 10000);
        d->chooseWaiting(QString::fromStdString(id));
        REQUIRE(QuickLook::click(w.w(), "approveDraft"));
        const auto shown = [&w]
        {
            const QObject* s = w.w()->findChild<QObject*>("runSheet");
            return s && s->property("opened").toBool();
        };

        UPDRAFT_TRY(shown() && QuickLook::enabled(w.w(), "yes"), 10000);
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY_COMPARE((*Json::parse(call("GET", "/admin/drafts/" + id, "").body))["state"].asString(),
                            std::string("sent"), 10000);
        UPDRAFT_TRY_COMPARE(d->waiting()->count(), 0, 10000);
        const std::string sent = call("GET", "/admin/commands", "").body;
        REQUIRE_MESSAGE((sent.find("echo drafted") == std::string::npos), sent); // sealed on this computer
        const auto odd = call(
            "POST", "/admin/drafts",
            R"({"reason":"Now","command":{"action":"run-script","override_window":true,"script":{"interpreter":"sh","body":"x"},"all":true}})");
        REQUIRE_MESSAGE((odd.status == 400 && odd.body.find("maintenance window") != std::string::npos), odd.body);
    }

    void aScriptGetsTimesOfItsOwn()
    {
        ScriptWorld w;
        w.core.scriptDesk()->offer(
            { w.script("bash", kBash).script, { false, {}, { ScriptWorld::kMac } }, 60, "clean.sh", {} });
        RunReview* r = w.desk()->review();
        UPDRAFT_TRY(QuickLook::item(w.w(), "when"), 10000);
        REQUIRE(!QuickLook::item(w.w(), "taskName"));
        UPDRAFT_COMPARE(r->verb(), QString("Approve and run"));
        r->times()->setOn(true);
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "taskName"), QString("clean.sh"));
        UPDRAFT_COMPARE(r->verb(), QString("Approve and schedule"));
        w.type("taskTime", "3");
        REQUIRE(!r->whyNot().isEmpty());
        REQUIRE(!QuickLook::enabled(w.w(), "yes"));
        w.look("scripts-10-schedule-wrong");
        w.type("taskTime", "04:15");
        w.type("taskName", "Clean up");
        r->times()->toggleDay(0);
        w.look("scripts-11-schedule");
        UPDRAFT_TRY(QuickLook::enabled(w.w(), "yes"), 5000);
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY_COMPARE(w.sent(), 1, 10000);
        UPDRAFT_TRY(!w.core.scriptDesk()->lastCommand().isEmpty(), 10000);
        const std::string task = w.core.scriptDesk()->lastCommand().toStdString();
        const auto approvedHere = w.core.approvedScripts().find(QString::fromStdString(task));
        REQUIRE(approvedHere);

        const auto say = [&](const std::string& id, const char* outcome, const char* code)
        {
            w.report(ScriptWorld::entry("command_result", id, ScriptWorld::kMac)
                         .set("outcome", outcome)
                         .set("code", code)
                         .set("final", true));
        };

        say(task, "applied", "scheduled");
        QThread::msleep(1100);
        w.finish(fleet::TaskRun::id(task, base::Time::now()), ScriptWorld::kMac, 0);
        ScriptsDesk* d = w.desk()->scripts();
        w.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(d->list()->count(), 2, 15000);
        UPDRAFT_COMPARE(d->list()->rows()[0].value("line").toString(), QString::fromUtf8("Passed · Clean up"));
        UPDRAFT_COMPARE(d->list()->rows()[1].value("line").toString(), QString::fromUtf8("Scheduled · Clean up"));
        REQUIRE(!act(d, fleet::JobControl::Op::Stop)["on"].toBool()); // the run is over
        d->choose(d->list()->rows()[1].value("key").toString());
        using Op = fleet::JobControl::Op;
        REQUIRE((act(d, Op::Stop)["on"].toBool() && act(d, Op::Pause)["on"].toBool() &&
                 !act(d, Op::Resume)["on"].toBool()));
        w.look("scripts-12-task");
        say(task, "applied", "task-paused");
        UPDRAFT_TRY(act(d, Op::Resume)["on"].toBool(), 15000);
        UPDRAFT_COMPARE(d->status(), QString("Schedule paused"));
        say(task, "applied", "task-stopped");
        UPDRAFT_TRY(!act(d, Op::Stop)["on"].toBool(), 15000);
    }

    void collectedFilesAreSavedAndPicturesShown()
    {
        ScriptWorld w(ScriptWorld::options(), false);
        QImage screen(320, 200, QImage::Format_RGB32);
        screen.fill(Qt::darkBlue);
        QByteArray png;
        QBuffer buffer(&png);
        REQUIRE((buffer.open(QIODevice::WriteOnly) && screen.save(&buffer, "PNG")));
        fleet::Command c = w.command(CommandAction::Collect, ScriptWorld::kMac);
        c.collect.names = { "app" };
        const std::string id = w.quietly(c);
        const auto made = [&](const std::string& name, const std::string& data)
        {
            bundle::BundleMaker::Options o;
            o.command = id;
            o.machine = ScriptWorld::kMac;
            o.maxSealed = 100000;
            o.readers = { w.pair.publicKey };
            o.sign = [&w](std::string_view t)
            {
                return Signature::make(DocumentKind::Output, t,
                                       test::TestMachines::secretOf(w.server, ScriptWorld::kMac))
                    ->signature;
            };

            o.whole["vm-screens"][name] = data;
            const auto m = bundle::BundleMaker::make({ { "vm-screens" } }, o);
            REQUIRE_MESSAGE(m.ok(), m.code);
            return base::Crypto::toBase64(m.sealed);
        };

        const std::string files = made("lab01.png", png.toStdString());
        w.state(id, ScriptWorld::kMac, "applied", "started");
        w.output(id, ScriptWorld::kMac, 1, "out", "vm-screens: 1 file, 1 KiB\n");
        w.output(id, ScriptWorld::kMac, 2, "file", files);
        w.desk()->setPlace(ConsoleDesk::Rollouts);
        w.desk()->rollouts()->setView(RolloutsDesk::Commands);
        OutputFeed* feed = w.desk()->rollouts()->commands()->output()->feed();
        UPDRAFT_TRY((w.client.refresh(), feed->text().contains("vm-screens")), 15000);
        REQUIRE(!QuickLook::item(w.w(), "saveFiles")); // not before all of it is here
        w.finish(id, ScriptWorld::kMac, 0);
        UPDRAFT_TRY(QuickLook::item(w.w(), "saveFiles"), 15000);
        REQUIRE(!QuickLook::text(w.w(), "output").contains(QString::fromStdString(files.substr(0, 20))));
        REQUIRE(QuickLook::click(w.w(), "saveFiles"));
        UPDRAFT_TRY(QuickLook::item(w.w(), "filesPath"), 5000);
        FilesDesk* f = w.desk()->files();
        REQUIRE(!QuickLook::enabled(w.w(), "yes")); // no key yet
        f->setPath(QString::fromStdString(w.path("publisher.key")));
        UPDRAFT_COMPARE(f->pathProblem(), QString("There is already a file with that name."));
        f->setPath(w.dir.filePath("nowhere/files.tar"));
        UPDRAFT_COMPARE(f->pathProblem(), QString("There is no such folder."));
        const QString target = w.dir.filePath("files.tar");
        f->setPath(target);
        REQUIRE(base::Fs::writeFileAtomic(w.path("other.key"), base::Crypto::toBase64(w.stranger.secretKey)));
        f->key()->use(QString::fromStdString(w.path("other.key")));
        f->key()->setRemember(false);
        REQUIRE(QuickLook::click(w.w(), "yes"));
        REQUIRE(!f->problem().isEmpty()); // not the one that signed it
        f->key()->use(QString::fromStdString(w.path("publisher.key")));
        UPDRAFT_COMPARE(f->problem(), QString());
        REQUIRE(QuickLook::click(w.w(), "showPictures"));
        UPDRAFT_COMPARE(f->pictures(), QStringList{ "lab01" });
        UPDRAFT_COMPARE(f->image().size(), QSize(320, 200));
        w.look("scripts-8-files");
        REQUIRE(QuickLook::click(w.w(), "yes"));
        UPDRAFT_TRY(!QuickLook::item(w.w(), "filesPath"), 5000);
        REQUIRE(QFileInfo::exists(target));
#ifndef Q_OS_WIN
        UPDRAFT_COMPARE(int(QFile::permissions(target) & 0x0077), 0);
#endif
        REQUIRE(w.said.last().startsWith("Saved to "));
        f->ask(
        {
            QString::fromStdString(id), ScriptWorld::kMac, QByteArray::fromStdString(made("bad.png", "<svg/>")),
            w.client.machineKeys(ScriptWorld::kMac)
        },
               true);
        f->key()->use(QString::fromStdString(w.path("publisher.key")));
        f->showPictures();
        REQUIRE((f->pictures().isEmpty() && f->problem().contains("no picture")));
        const QByteArray sealed = QByteArray::fromStdString(files);
        f->ask({ QString::fromStdString(id), ScriptWorld::kMac, sealed, {} }, true); // whose key it is, nobody said
        UPDRAFT_TRY(QuickLook::text(w.w(), "filesDoubt").contains("may not have sent these"), 5000);
        f->ask({ QString::fromStdString(id), ScriptWorld::kMac, sealed, { w.stranger.publicKey } }, true);
        UPDRAFT_COMPARE(f->doubt(), QString());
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
