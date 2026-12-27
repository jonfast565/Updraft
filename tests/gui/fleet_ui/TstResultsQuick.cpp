// The combined results in their window: how a command's answers are read, and every way there from
// the console. UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../../results/FakeFleet.h"
#include "Refresher.h"
#include "ScriptWorld.h"
#include "Shown.h"
#include "updraft/rollout/PlanCodec.h"

#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSignalSpy>

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using results::ResultFile;
using test::FakeFleet;
using test::QuickLook;
using test::ScriptWorld;

class TstResultsQuick
{
public:
    void aScriptIsGroupedSearchedAndCompared()
    {
        Shown shown;
        shown.fleet.addMachines(45);
        shown.fleet.all("cmd-1");
        const std::string usual = "checking disk\nroot 41% used\nall good\n";

        for (int i = 0; i < 41; ++i)
        {
            shown.fleet.done("cmd-1", i, 0, usual, {}, 3 + i % 4);
        }

        shown.fleet.done("cmd-1", 41, 1, "checking disk\nroot 97% used\nTOO FULL\n", "disk: 97%\n", 9);
        shown.fleet.state("cmd-1", 42, "applied", "started", false);
        shown.fleet.state("cmd-1", 43, "refused", "scripts-off", true);
        shown.fleet.machines[44].presence = "Offline";
        shown.show({ { "cmd-1" }, std::nullopt, true });
        ResultsBoard& board = shown.board;
        UPDRAFT_COMPARE(board.progress(), QString("Partial: 43 of 45 finished, 1 running, 1 no answer"));
        REQUIRE(board.summary().contains("Exit codes: 0 on 41, 1 on 1"));
        ScriptWorld::look(shown.window.get(), "results-1-summary");
        board.setTab(ResultsBoard::Groups);
        UPDRAFT_COMPARE(board.groups()->rows()[0]["text"].toString(), QString("41 machines printed the same"));
        UPDRAFT_COMPARE(board.groupText(), QString::fromStdString(usual));
        REQUIRE(!board.canCompare());
        REQUIRE(!shown.group("No answer (offline)").isEmpty());
        REQUIRE(!shown.group("Refused (scripts are off there)").isEmpty());
        board.setGroup(shown.group("1 machine printed this"));
        REQUIRE(board.groupText().contains("--- stderr ---\ndisk: 97%"));
        REQUIRE(QuickLook::click(shown.window.get(), "groupCompare"));
        REQUIRE(board.groupText().contains("-root 41% used"));
        REQUIRE(QuickLook::text(shown.window.get(), "groupTextText").contains("+TOO FULL"));
        ScriptWorld::look(shown.window.get(), "results-2-groups");
        // all output is searched, and names; the filters go together
        ScriptWorld::type(shown.window.get(), "resultsSearch", "too full");
        shown.settle();
        UPDRAFT_COMPARE(board.visibleRows().size(), std::size_t(1));
        REQUIRE(QuickLook::item(shown.window.get(), "resultsNote"));
        REQUIRE(board.note().contains("Showing 1 of 45 machines."));
        board.setSearch("web00");
        shown.settle();
        UPDRAFT_COMPARE(board.visibleRows().size(), std::size_t(9));
        board.setSearch("nowhere");
        shown.settle();
        UPDRAFT_COMPARE(board.state(), int(ResultsBoard::NoMatch));
        ScriptWorld::look(shown.window.get(), "results-3-no-match");
        REQUIRE(QuickLook::click(shown.window.get(), "emptyAction"));
        shown.settle();
        shown.pick("Refused");
        UPDRAFT_COMPARE(board.visibleRows().size(), std::size_t(1));
        board.setTab(ResultsBoard::Machines);
        REQUIRE(board.machineText().contains("Refused (scripts are off there): it has no output."));
        board.setOutcome(0);
        shown.settle();
        UPDRAFT_COMPARE(board.machines()->count(), 45);
        board.setMachine("cmd-1/" + QString::fromStdString(FakeFleet::id(42)));
        REQUIRE(board.machineText().contains("Not finished"));                    // never an empty pane
        REQUIRE(QuickLook::click(shown.window.get(), "resultsMachinesHeading3")); // by seconds, as numbers
        REQUIRE(QuickLook::click(shown.window.get(), "resultsMachinesHeading3"));
        UPDRAFT_COMPARE(board.machineSort(), 3);
        REQUIRE(board.machineDown());
        UPDRAFT_COMPARE(Shown::cells(board.machines(), 0)[3], QString("9"));
        UPDRAFT_COMPARE(Shown::cells(board.machines(), 44)[3], QString()); // nothing known is last
        UPDRAFT_COMPARE(board.machine(),
                        "cmd-1/" + QString::fromStdString(FakeFleet::id(42))); // sorting keeps the choice
        ScriptWorld::look(shown.window.get(), "results-4-machines");
        // machine by machine it copies, and in groups it copies those
        REQUIRE(board.text().contains("== web042 (000000"));
        board.setTab(ResultsBoard::Groups);
        REQUIRE(QuickLook::click(shown.window.get(), "resultsCopy"));
        REQUIRE(QGuiApplication::clipboard()->text().contains("PARTIAL: 43 of 45 finished"));
        REQUIRE(QGuiApplication::clipboard()->text().contains("== 41 machines printed the same =="));
        // what is ignored is said
        REQUIRE(QuickLook::click(shown.window.get(), "ignoreBlanks"));
        REQUIRE(QuickLook::click(shown.window.get(), "ignoreNames"));
        shown.settle();
        REQUIRE(board.note().contains("Ignoring trailing blanks, machine names"));

        // the last ones answer
        for (const int i : { 42, 44 })
        {
            shown.fleet.done("cmd-1", i, 0, usual);
        }

        shown.again();
        UPDRAFT_COMPARE(board.progress(), QString("All 45 finished: 43 succeeded, 1 failed, 1 refused"));
        REQUIRE(board.groups()->rows()[0]["text"].toString().startsWith("43 machines"));
    }

    void savingWritesWhatIsShown()
    {
        Shown shown;
        shown.fleet.addMachines(3);
        shown.fleet.all("cmd-1");

        for (int i = 0; i < 3; ++i)
        {
            shown.fleet.done("cmd-1", i, i, "{\"free\": " + std::to_string(i * 5) + ", \"os\": \"=x\"}\n");
        }

        shown.show({ { "cmd-1" }, std::nullopt, true });
        ResultsBoard& board = shown.board;
        UPDRAFT_COMPARE(board.tabs().last(), QString("Values"));
        board.setTab(ResultsBoard::Values);
        UPDRAFT_COMPARE(board.valueColumns()[1].toMap()["text"].toString(), QString("free"));
        board.sortValues(1);
        board.sortValues(1);
        UPDRAFT_COMPARE(Shown::cells(board.values(), 0),
                        QStringList({ "web003", "10", "=x" })); // as numbers, not as text
        ScriptWorld::look(shown.window.get(), "results-5-values");
        QTemporaryDir dir;
        QSignalSpy saved(&board, &ResultsBoard::saved);
        shown.pick("Failed");
        const auto ask = [&dir](QString* filter)
        {
            *filter = ResultsRead::filters()[1];
            return dir.filePath("r.csv");
        };

        board.setAskPath(ask);
        REQUIRE(QuickLook::click(shown.window.get(), "resultsSave"));
        UPDRAFT_TRY(saved.size() == 1, 10000);
        REQUIRE(saved.first().first().toBool());
        REQUIRE(board.said().contains("readable only by you"));
        QFile csv(dir.filePath("r.csv"));
        REQUIRE(csv.open(QIODevice::ReadOnly));
        UPDRAFT_COMPARE(csv.readAll().count("\r\n"), qsizetype(3)); // the header and the two that failed
#ifndef Q_OS_WIN
        UPDRAFT_COMPARE(int(csv.permissions() & 0x0077), 0);
#endif
        board.saveTo(dir.filePath("no/such/dir.csv"), ResultFile::Format::Csv);
        UPDRAFT_TRY(saved.size() == 2, 10000);
        REQUIRE((!saved.last().first().toBool() && board.saidTone() == int(ui_style::Tone::Danger)));
        UPDRAFT_COMPARE(int(ResultsRead::formatOf("a.json", ResultsRead::filters()[0])), int(ResultFile::Format::Json));
        UPDRAFT_COMPARE(int(ResultsRead::formatOf("a.txt", ResultsRead::filters()[1])), int(ResultFile::Format::Text));

        Shown other;
        other.fleet.addMachines(1);
        other.fleet.all("cmd-1");
        other.fleet.done("cmd-1", 0, 0, "two\nlines\x1b[31m<b>\n");
        other.show({ { "cmd-1" }, std::nullopt, true });
        UPDRAFT_COMPARE(other.board.tabs().size(), qsizetype(3));
        other.board.setTab(ResultsBoard::Machines);
        UPDRAFT_COMPARE(QuickLook::text(other.window.get(), "resultsOutputText"),
                        QString("two\nlines<b>\n")); // text, not markup, without the escape
    }

    void installsAreGroupedByHowTheyEnded()
    {
        Shown shown;
        shown.fleet.addMachines(20);

        for (auto& m : shown.fleet.machines)
        {
            m.product = "acme-app";
            m.installed = "2.1.0";
        }

        auto& all = shown.fleet.all("cmd-1");
        all.action = "install";
        all.subject = "acme-app";
        all.version = "2.1.0";

        for (int i = 0; i < 20; ++i)
        {
            const bool bad = i >= 17;
            shown.fleet.state("cmd-1", i, "applied", "", false);
            auto& result = all.results[FakeFleet::id(i)];
            result.fields.set("install", bad ? (i == 19 ? "rolledback" : "failed") : "succeeded");
            result.out = "Unpacking acme-app 2.1.0\nCopying 214 files\n";
            result.err = bad ? "[error] health check: port 8080 does not answer\n" : "";

            if (bad)
            {
                shown.fleet.machines[std::size_t(i)].installed = "2.0.0";
            }
        }

        shown.show({ { "cmd-1" }, std::nullopt, true });
        ResultsBoard& board = shown.board;
        UPDRAFT_COMPARE(board.title(), QString("Install acme-app 2.1.0"));
        UPDRAFT_COMPARE(board.groups()->rows()[0]["text"].toString(), QString("17 machines: Succeeded, on 2.1.0"));
        REQUIRE(!shown.group("2 machines: Failed, on 2.0.0").isEmpty());
        board.setTab(ResultsBoard::Groups);
        board.setGroup(shown.group("1 machine: Failed (rolled back), on 2.0.0"));
        REQUIRE(board.groupText().contains("port 8080 does not answer"));
        REQUIRE(!QuickLook::item(shown.window.get(), "ignoreBlanks")); // nothing is grouped by output here
        ScriptWorld::look(shown.window.get(), "results-6-install");
    }

    void whatIsNotThereIsSaid()
    {
        Shown shown;
        shown.board.clear("Asking the fleet server…", ResultsSink::Blank::Asking);
        shown.window->show();
        UPDRAFT_COMPARE(shown.board.state(), int(ResultsBoard::Loading));
        REQUIRE(!shown.board.canSave());
        shown.fleet.addMachines(1);
        shown.fleet.status = 500;
        shown.show({ { "cmd-1" }, std::nullopt, true });
        UPDRAFT_COMPARE(shown.board.state(), int(ResultsBoard::Failed));
        REQUIRE(!shown.board.detail().isEmpty());
        shown.fleet.status = 200;
        shown.fleet.all("cmd-1");
        shown.fleet.done("cmd-1", 0, 0, "ok\n");
        shown.again();
        UPDRAFT_COMPARE(shown.board.state(), int(ResultsBoard::Shown));
        shown.fleet.status = 500; // what is known stays, and the fault is said
        shown.again();
        UPDRAFT_COMPARE(shown.board.state(), int(ResultsBoard::Shown));
        REQUIRE(!shown.board.note().isEmpty());
        UPDRAFT_COMPARE(shown.board.noteTone(), int(ui_style::Tone::Danger));
        shown.board.clear("No ring of this rollout is approved yet.", ResultsSink::Blank::Nothing);
        UPDRAFT_COMPARE(shown.board.state(), int(ResultsBoard::Empty));
        UPDRAFT_COMPARE(shown.board.detail(), QString("No ring of this rollout is approved yet."));
    }

    // The Rollouts page, the Scripts page, machines that share a push, and a notice: each opens this window, never the
    // old one.
    void everyPageOpensTheSameWindow()
    {
        ScriptWorld world;
        const std::string packages = world.quietly(
            [&]
            {
                auto command = world.command(fleet::CommandAction::Packages, "");
                command.packages.op = fleet::Packages::Op::Install;

                command.packages.packages =
                {
                    {
                        "htop",
                        ""
                    }
                };

                return command;
            }());
        world.output(packages, ScriptWorld::kMac, 1, "out", "htop 3.3.0-4\n");
        world.finish(packages, ScriptWorld::kMac, 0);
        world.finish(packages, ScriptWorld::kPc, 1);
        const std::string script = world.quietly(world.script("sh", "echo hi\n"));
        world.output(script, ScriptWorld::kMac, 1, "out", "hi\n");
        world.finish(script, ScriptWorld::kMac, 0);
        ResultsWindows* open = world.made->results();
        const auto opened = [&]
        {
            REQUIRE(open->count() == 1);
            UPDRAFT_TRY(open->board()->state() == ResultsBoard::Shown && !open->board()->working(), 20000);
            return open->board();
        };

        const auto close = [&]
        {
            open->window()->close();
            UPDRAFT_TRY_COMPARE(open->count(), 0, 5000);
        };

        world.desk()->setPlace(ConsoleDesk::Rollouts);
        world.desk()->rollouts()->setView(RolloutsDesk::Commands);
        CommandsDesk* commands = world.desk()->rollouts()->commands();
        UPDRAFT_TRY((test::Refresher::again(world.client), commands->list()->count() == 2), 15000);
        commands->choose(QString::fromStdString(packages));
        commands->showResults();
        UPDRAFT_COMPARE(opened()->title(), QString("OS packages: install htop"));
        UPDRAFT_TRY_COMPARE(open->board()->progress(), QString("All 2 finished: 1 succeeded, 1 failed"), 10000);
        close();

        world.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(world.desk()->scripts()->list()->count(), 1, 10000);
        REQUIRE(QuickLook::click(world.w(), "scriptResults"));
        UPDRAFT_COMPARE(opened()->report().pushes.at(0).id, script);
        UPDRAFT_COMPARE(open->board()->report().rows.size(), std::size_t(1));
        close();

        world.desk()->machines()->open(ScriptWorld::kPc);
        QVariantList shared = world.desk()->sharedResults();
        UPDRAFT_COMPARE(shared.size(), qsizetype(1)); // the script was for the other one
        REQUIRE(shared[0].toMap()["title"].toString().startsWith("OS packages: install htop"));
        world.desk()->showShared(shared[0].toMap()["command"].toString());
        UPDRAFT_TRY(opened()->visibleRows().size() == 1, 10000); // and only what it did there
        close();

        world.desk()->handleAction("results:" + QString::fromStdString(script));
        UPDRAFT_COMPARE(opened()->report().pushes.at(0).id, script);
        close();
        world.desk()->handleAction("results:cmd-none");
        UPDRAFT_TRY(open->board()->detail().contains("does not have that command"), 10000);
        UPDRAFT_COMPARE(open->board()->state(), int(ResultsBoard::Failed));
        ScriptWorld::look(open->window(), "results-7-failed");
        close();
    }

    void aStagedRolloutIsShownAsThePageCountsIt()
    {
        ScriptWorld world;
        rollout::Plan plan;
        plan.id = rollout::Plan::newId();
        plan.name = "Fix the clocks";
        plan.created = base::Time::now();
        plan.server = rollout::Plan::canonicalServer(world.base().toStdString());

        plan.rings =
        {
            *rollout::PlanCodec::ringFromText("group:lab,soak=1h,min-results=1"),
            *rollout::PlanCodec::ringFromText("everyone")
        };

        rollout::CommandChange change;
        change.command.action = fleet::CommandAction::RunScript;
        change.command.script.interpreter = "sh";
        change.command.script.body = "echo hi\n";
        plan.command = change;
        std::string cmds[2];
        const std::string ids[2] = { ScriptWorld::kMac, ScriptWorld::kPc };

        for (int ring = 0; ring < 2; ++ring)
        {
            cmds[ring] = world.quietly(world.script("sh", "echo hi\n", ids[ring]));
            rollout::ApprovedRing approvedRing;
            approvedRing.at = base::Time::now();

            approvedRing.sends =
            {
                {
                    cmds[ring],
                    { ids[ring] },
                    true
                }
            };

            plan.approvedRings.push_back(approvedRing);
        }

        std::string why;
        REQUIRE_MESSAGE(publish::PlanStore(world.path("plans")).save(&plan, &why), why);
        world.finish(cmds[0], ids[0], 0);
        const QString id = QString::fromStdString(plan.id);
        world.plans->refresh();
        UPDRAFT_TRY((test::Refresher::again(world.client), world.plans->view(id) && world.plans->view(id)->seen),
                    20000);
        world.core.resultsDesk()->openRollout(id);
        ResultsWindows* open = world.made->results();
        ResultsBoard* board = open->board();
        UPDRAFT_TRY(board->report().rings.size() == 2, 20000);

        const auto verdict = *world.plans->view(id)->verdict();
        for (std::size_t i = 0; i < 2; ++i)
        {
            UPDRAFT_COMPARE(board->report().rings[i].healthy, verdict.rings[i].healthy);
            UPDRAFT_COMPARE(board->report().rings[i].waiting, verdict.rings[i].waiting);
        }

        UPDRAFT_COMPARE(board->title(), QString("Fix the clocks"));
        UPDRAFT_COMPARE(board->rings().size(), qsizetype(3));
        REQUIRE(QuickLook::item(open->window(), "resultsRing"));
        ScriptWorld::look(open->window(), "results-8-rollout");
        board->setRing(2);
        UPDRAFT_TRY(!board->working() && board->visibleRows().size() == 1, 10000);
        REQUIRE((board->summary().contains("Ring 2") && !board->summary().contains("Ring 1") &&
                 board->summary().contains("1 waiting")));
        world.core.session()->signOut();
        UPDRAFT_TRY_COMPARE(open->count(), 0, 5000); // output does not outlast the sign-in
    }
};

UPDRAFT_CASE(TstResultsQuick, aScriptIsGroupedSearchedAndCompared)
UPDRAFT_CASE(TstResultsQuick, savingWritesWhatIsShown)
UPDRAFT_CASE(TstResultsQuick, installsAreGroupedByHowTheyEnded)
UPDRAFT_CASE(TstResultsQuick, whatIsNotThereIsSaid)
UPDRAFT_CASE(TstResultsQuick, everyPageOpensTheSameWindow)
UPDRAFT_CASE(TstResultsQuick, aStagedRolloutIsShownAsThePageCountsIt)
