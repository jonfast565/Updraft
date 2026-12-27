// The combined results in their window: how a command's answers are read, and every way there from
// the console. UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "FakeFleet.h"
#include "ScriptWorld.h"
#include "updraft/quick_style/Engine.h"

#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSignalSpy>

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using results::Collector;
using results::ResultFile;
using test::FakeFleet;
using test::QuickLook;
using test::ScriptWorld;

namespace
{

// The window on what a collector found out about a fake fleet.
struct Shown
{
    FakeFleet fleet;
    std::unique_ptr<Collector> collector;
    ResultsBoard board;
    std::unique_ptr<QQuickWindow> window = quick_style::Engine::shared().window(
        "Updraft.Fleet", "ResultsMain", { { "board", QVariant::fromValue(&board) } });

    void show(const Collector::Request& r)
    {
        collector = std::make_unique<Collector>(fleet.get(), r);
        window->show();
        again();
    }

    void again()
    {
        fleet.round(*collector);
        board.setReport(collector->report(), collector->texts(), QString::fromStdString(collector->problem()));
        settle();
    }

    void settle() const
    {
        UPDRAFT_TRY(!board.working(), 20000);
        QuickLook::settle();
    }

    QString group(const QString& text)
    {
        for (const QVariantMap& r : board.groups()->rows())
        {
            if (r["text"].toString().contains(text))
            {
                return r["key"].toString();
            }
        }

        return {};
    }

    static QStringList cells(const RowsModel* m, int row) { return m->rows()[row]["cells"].toStringList(); }

    int pick(const QString& outcome)
    {
        const int i = int(ResultsBoard::outcomes().indexOf(outcome));
        board.setOutcome(i);
        settle();
        return i;
    }
};

} // namespace

class TstResultsQuick
{
public:
    void aScriptIsGroupedSearchedAndCompared()
    {
        Shown s;
        s.fleet.addMachines(45);
        s.fleet.all("cmd-1");
        const std::string usual = "checking disk\nroot 41% used\nall good\n";

        for (int i = 0; i < 41; ++i)
        {
            s.fleet.done("cmd-1", i, 0, usual, {}, 3 + i % 4);
        }

        s.fleet.done("cmd-1", 41, 1, "checking disk\nroot 97% used\nTOO FULL\n", "disk: 97%\n", 9);
        s.fleet.state("cmd-1", 42, "applied", "started", false);
        s.fleet.state("cmd-1", 43, "refused", "scripts-off", true);
        s.fleet.machines[44].presence = "Offline";
        s.show({ { "cmd-1" }, std::nullopt, true });
        ResultsBoard& b = s.board;
        UPDRAFT_COMPARE(b.progress(), QString("Partial: 43 of 45 finished, 1 running, 1 no answer"));
        REQUIRE(b.summary().contains("Exit codes: 0 on 41, 1 on 1"));
        ScriptWorld::look(s.window.get(), "results-1-summary");
        b.setTab(ResultsBoard::Groups);
        UPDRAFT_COMPARE(b.groups()->rows()[0]["text"].toString(), QString("41 machines printed the same"));
        UPDRAFT_COMPARE(b.groupText(), QString::fromStdString(usual));
        REQUIRE(!b.canCompare());
        REQUIRE(!s.group("No answer (offline)").isEmpty());
        REQUIRE(!s.group("Refused (scripts are off there)").isEmpty());
        b.setGroup(s.group("1 machine printed this"));
        REQUIRE(b.groupText().contains("--- stderr ---\ndisk: 97%"));
        REQUIRE(QuickLook::click(s.window.get(), "groupCompare"));
        REQUIRE(b.groupText().contains("-root 41% used"));
        REQUIRE(QuickLook::text(s.window.get(), "groupTextText").contains("+TOO FULL"));
        ScriptWorld::look(s.window.get(), "results-2-groups");
        // all output is searched, and names; the filters go together
        ScriptWorld::type(s.window.get(), "resultsSearch", "too full");
        s.settle();
        UPDRAFT_COMPARE(b.visibleRows().size(), std::size_t(1));
        REQUIRE(QuickLook::item(s.window.get(), "resultsNote"));
        REQUIRE(b.note().contains("Showing 1 of 45 machines."));
        b.setSearch("web00");
        s.settle();
        UPDRAFT_COMPARE(b.visibleRows().size(), std::size_t(9));
        b.setSearch("nowhere");
        s.settle();
        UPDRAFT_COMPARE(b.state(), int(ResultsBoard::NoMatch));
        ScriptWorld::look(s.window.get(), "results-3-no-match");
        REQUIRE(QuickLook::click(s.window.get(), "emptyAction"));
        s.settle();
        s.pick("Refused");
        UPDRAFT_COMPARE(b.visibleRows().size(), std::size_t(1));
        b.setTab(ResultsBoard::Machines);
        REQUIRE(b.machineText().contains("Refused (scripts are off there): it has no output."));
        b.setOutcome(0);
        s.settle();
        UPDRAFT_COMPARE(b.machines()->count(), 45);
        b.setMachine("cmd-1/" + QString::fromStdString(FakeFleet::id(42)));
        REQUIRE(b.machineText().contains("Not finished"));                    // never an empty pane
        REQUIRE(QuickLook::click(s.window.get(), "resultsMachinesHeading3")); // by seconds, as numbers
        REQUIRE(QuickLook::click(s.window.get(), "resultsMachinesHeading3"));
        UPDRAFT_COMPARE(b.machineSort(), 3);
        REQUIRE(b.machineDown());
        UPDRAFT_COMPARE(Shown::cells(b.machines(), 0)[3], QString("9"));
        UPDRAFT_COMPARE(Shown::cells(b.machines(), 44)[3], QString());                      // nothing known is last
        UPDRAFT_COMPARE(b.machine(), "cmd-1/" + QString::fromStdString(FakeFleet::id(42))); // sorting keeps the choice
        ScriptWorld::look(s.window.get(), "results-4-machines");
        // machine by machine it copies, and in groups it copies those
        REQUIRE(b.text().contains("== web042 (000000"));
        b.setTab(ResultsBoard::Groups);
        REQUIRE(QuickLook::click(s.window.get(), "resultsCopy"));
        REQUIRE(QGuiApplication::clipboard()->text().contains("PARTIAL: 43 of 45 finished"));
        REQUIRE(QGuiApplication::clipboard()->text().contains("== 41 machines printed the same =="));
        // what is ignored is said
        REQUIRE(QuickLook::click(s.window.get(), "ignoreBlanks"));
        REQUIRE(QuickLook::click(s.window.get(), "ignoreNames"));
        s.settle();
        REQUIRE(b.note().contains("Ignoring trailing blanks, machine names"));

        // the last ones answer
        for (const int i : { 42, 44 })
        {
            s.fleet.done("cmd-1", i, 0, usual);
        }

        s.again();
        UPDRAFT_COMPARE(b.progress(), QString("All 45 finished: 43 succeeded, 1 failed, 1 refused"));
        REQUIRE(b.groups()->rows()[0]["text"].toString().startsWith("43 machines"));
    }

    void savingWritesWhatIsShown()
    {
        Shown s;
        s.fleet.addMachines(3);
        s.fleet.all("cmd-1");

        for (int i = 0; i < 3; ++i)
        {
            s.fleet.done("cmd-1", i, i, "{\"free\": " + std::to_string(i * 5) + ", \"os\": \"=x\"}\n");
        }

        s.show({ { "cmd-1" }, std::nullopt, true });
        ResultsBoard& b = s.board;
        UPDRAFT_COMPARE(b.tabs().last(), QString("Values"));
        b.setTab(ResultsBoard::Values);
        UPDRAFT_COMPARE(b.valueColumns()[1].toMap()["text"].toString(), QString("free"));
        b.sortValues(1);
        b.sortValues(1);
        UPDRAFT_COMPARE(Shown::cells(b.values(), 0), QStringList({ "web003", "10", "=x" })); // as numbers, not as text
        ScriptWorld::look(s.window.get(), "results-5-values");
        QTemporaryDir dir;
        QSignalSpy saved(&b, &ResultsBoard::saved);
        s.pick("Failed");
        b.setAskPath(
            [&dir](QString* filter)
            {
                *filter = ResultsRead::filters()[1];
                return dir.filePath("r.csv");
            });
        REQUIRE(QuickLook::click(s.window.get(), "resultsSave"));
        UPDRAFT_TRY(saved.size() == 1, 10000);
        REQUIRE(saved.first().first().toBool());
        REQUIRE(b.said().contains("readable only by you"));
        QFile csv(dir.filePath("r.csv"));
        REQUIRE(csv.open(QIODevice::ReadOnly));
        UPDRAFT_COMPARE(csv.readAll().count("\r\n"), qsizetype(3)); // the header and the two that failed
#ifndef Q_OS_WIN
        UPDRAFT_COMPARE(int(csv.permissions() & 0x0077), 0);
#endif
        b.saveTo(dir.filePath("no/such/dir.csv"), ResultFile::Format::Csv);
        UPDRAFT_TRY(saved.size() == 2, 10000);
        REQUIRE((!saved.last().first().toBool() && b.saidTone() == int(ui_style::Tone::Danger)));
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
        Shown s;
        s.fleet.addMachines(20);

        for (auto& m : s.fleet.machines)
        {
            m.product = "acme-app";
            m.installed = "2.1.0";
        }

        auto& c = s.fleet.all("cmd-1");
        c.action = "install";
        c.subject = "acme-app";
        c.version = "2.1.0";

        for (int i = 0; i < 20; ++i)
        {
            const bool bad = i >= 17;
            s.fleet.state("cmd-1", i, "applied", "", false);
            auto& r = c.results[FakeFleet::id(i)];
            r.fields.set("install", bad ? (i == 19 ? "rolledback" : "failed") : "succeeded");
            r.out = "Unpacking acme-app 2.1.0\nCopying 214 files\n";
            r.err = bad ? "[error] health check: port 8080 does not answer\n" : "";

            if (bad)
            {
                s.fleet.machines[std::size_t(i)].installed = "2.0.0";
            }
        }

        s.show({ { "cmd-1" }, std::nullopt, true });
        ResultsBoard& b = s.board;
        UPDRAFT_COMPARE(b.title(), QString("Install acme-app 2.1.0"));
        UPDRAFT_COMPARE(b.groups()->rows()[0]["text"].toString(), QString("17 machines: Succeeded, on 2.1.0"));
        REQUIRE(!s.group("2 machines: Failed, on 2.0.0").isEmpty());
        b.setTab(ResultsBoard::Groups);
        b.setGroup(s.group("1 machine: Failed (rolled back), on 2.0.0"));
        REQUIRE(b.groupText().contains("port 8080 does not answer"));
        REQUIRE(!QuickLook::item(s.window.get(), "ignoreBlanks")); // nothing is grouped by output here
        ScriptWorld::look(s.window.get(), "results-6-install");
    }

    void whatIsNotThereIsSaid()
    {
        Shown s;
        s.board.clear("Asking the fleet server…", ResultsSink::Blank::Asking);
        s.window->show();
        UPDRAFT_COMPARE(s.board.state(), int(ResultsBoard::Loading));
        REQUIRE(!s.board.canSave());
        s.fleet.addMachines(1);
        s.fleet.status = 500;
        s.show({ { "cmd-1" }, std::nullopt, true });
        UPDRAFT_COMPARE(s.board.state(), int(ResultsBoard::Failed));
        REQUIRE(!s.board.detail().isEmpty());
        s.fleet.status = 200;
        s.fleet.all("cmd-1");
        s.fleet.done("cmd-1", 0, 0, "ok\n");
        s.again();
        UPDRAFT_COMPARE(s.board.state(), int(ResultsBoard::Shown));
        s.fleet.status = 500; // what is known stays, and the fault is said
        s.again();
        UPDRAFT_COMPARE(s.board.state(), int(ResultsBoard::Shown));
        REQUIRE(!s.board.note().isEmpty());
        UPDRAFT_COMPARE(s.board.noteTone(), int(ui_style::Tone::Danger));
        s.board.clear("No ring of this rollout is approved yet.", ResultsSink::Blank::Nothing);
        UPDRAFT_COMPARE(s.board.state(), int(ResultsBoard::Empty));
        UPDRAFT_COMPARE(s.board.detail(), QString("No ring of this rollout is approved yet."));
    }

    // The Rollouts page, the Scripts page, machines that share a push, and a notice: each opens this window, never the old one.
    void everyPageOpensTheSameWindow()
    {
        ScriptWorld w;
        const std::string packages = w.quietly(
            [&]
            {
                auto c = w.command(fleet::CommandAction::Packages, "");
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
        w.output(packages, ScriptWorld::kMac, 1, "out", "htop 3.3.0-4\n");
        w.finish(packages, ScriptWorld::kMac, 0);
        w.finish(packages, ScriptWorld::kPc, 1);
        const std::string script = w.quietly(w.script("sh", "echo hi\n"));
        w.output(script, ScriptWorld::kMac, 1, "out", "hi\n");
        w.finish(script, ScriptWorld::kMac, 0);
        ResultsWindows* open = w.made->results();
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

        w.desk()->setPlace(ConsoleDesk::Rollouts);
        w.desk()->rollouts()->setView(RolloutsDesk::Commands);
        CommandsDesk* commands = w.desk()->rollouts()->commands();
        UPDRAFT_TRY((w.client.refresh(), commands->list()->count() == 2), 15000);
        commands->choose(QString::fromStdString(packages));
        commands->showResults();
        UPDRAFT_COMPARE(opened()->title(), QString("OS packages: install htop"));
        UPDRAFT_TRY_COMPARE(open->board()->progress(), QString("All 2 finished: 1 succeeded, 1 failed"), 10000);
        close();

        w.desk()->setPlace(ConsoleDesk::Scripts);
        UPDRAFT_TRY_COMPARE(w.desk()->scripts()->list()->count(), 1, 10000);
        REQUIRE(QuickLook::click(w.w(), "scriptResults"));
        UPDRAFT_COMPARE(opened()->report().pushes.at(0).id, script);
        UPDRAFT_COMPARE(open->board()->report().rows.size(), std::size_t(1));
        close();

        w.desk()->machines()->open(ScriptWorld::kPc);
        QVariantList shared = w.desk()->sharedResults();
        UPDRAFT_COMPARE(shared.size(), qsizetype(1)); // the script was for the other one
        REQUIRE(shared[0].toMap()["title"].toString().startsWith("OS packages: install htop"));
        w.desk()->showShared(shared[0].toMap()["command"].toString());
        UPDRAFT_TRY(opened()->visibleRows().size() == 1, 10000); // and only what it did there
        close();

        w.desk()->handleAction("results:" + QString::fromStdString(script));
        UPDRAFT_COMPARE(opened()->report().pushes.at(0).id, script);
        close();
        w.desk()->handleAction("results:cmd-none");
        UPDRAFT_TRY(open->board()->detail().contains("does not have that command"), 10000);
        UPDRAFT_COMPARE(open->board()->state(), int(ResultsBoard::Failed));
        ScriptWorld::look(open->window(), "results-7-failed");
        close();
    }

    void aStagedRolloutIsShownAsThePageCountsIt()
    {
        ScriptWorld w;
        rollout::Plan p;
        p.id = rollout::Plan::newId();
        p.name = "Fix the clocks";
        p.created = base::Time::now();
        p.server = rollout::Plan::canonicalServer(w.base().toStdString());

        p.rings =
        {
            *rollout::PlanCodec::ringFromText("group:lab,soak=1h,min-results=1"),
            *rollout::PlanCodec::ringFromText("everyone")
        };

        rollout::CommandChange change;
        change.command.action = fleet::CommandAction::RunScript;
        change.command.script.interpreter = "sh";
        change.command.script.body = "echo hi\n";
        p.command = change;
        std::string cmds[2];
        const std::string ids[2] = { ScriptWorld::kMac, ScriptWorld::kPc };

        for (int ring = 0; ring < 2; ++ring)
        {
            cmds[ring] = w.quietly(w.script("sh", "echo hi\n", ids[ring]));
            rollout::ApprovedRing s;
            s.at = base::Time::now();

            s.sends =
            {
                {
                    cmds[ring],
                    { ids[ring] },
                    true
                }
            };

            p.approvedRings.push_back(s);
        }

        std::string why;
        REQUIRE_MESSAGE(publish::PlanStore(w.path("plans")).save(&p, &why), why);
        w.finish(cmds[0], ids[0], 0);
        const QString id = QString::fromStdString(p.id);
        w.plans->refresh();
        UPDRAFT_TRY((w.client.refresh(), w.plans->view(id) && w.plans->view(id)->seen), 20000);
        w.core.resultsDesk()->openRollout(id);
        ResultsWindows* open = w.made->results();
        ResultsBoard* b = open->board();
        UPDRAFT_TRY(b->report().rings.size() == 2, 20000);

        const auto verdict = *w.plans->view(id)->verdict();
        for (std::size_t i = 0; i < 2; ++i)
        {
            UPDRAFT_COMPARE(b->report().rings[i].healthy, verdict.rings[i].healthy);
            UPDRAFT_COMPARE(b->report().rings[i].waiting, verdict.rings[i].waiting);
        }

        UPDRAFT_COMPARE(b->title(), QString("Fix the clocks"));
        UPDRAFT_COMPARE(b->rings().size(), qsizetype(3));
        REQUIRE(QuickLook::item(open->window(), "resultsRing"));
        ScriptWorld::look(open->window(), "results-8-rollout");
        b->setRing(2);
        UPDRAFT_TRY(!b->working() && b->visibleRows().size() == 1, 10000);
        REQUIRE((b->summary().contains("Ring 2") && !b->summary().contains("Ring 1") &&
                 b->summary().contains("1 waiting")));
        w.core.session()->signOut();
        UPDRAFT_TRY_COMPARE(open->count(), 0, 5000); // output does not outlast the sign-in
    }
};

UPDRAFT_CASE(TstResultsQuick, aScriptIsGroupedSearchedAndCompared)
UPDRAFT_CASE(TstResultsQuick, savingWritesWhatIsShown)
UPDRAFT_CASE(TstResultsQuick, installsAreGroupedByHowTheyEnded)
UPDRAFT_CASE(TstResultsQuick, whatIsNotThereIsSaid)
UPDRAFT_CASE(TstResultsQuick, everyPageOpensTheSameWindow)
UPDRAFT_CASE(TstResultsQuick, aStagedRolloutIsShownAsThePageCountsIt)
