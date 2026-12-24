// The combined results in the console (offscreen): the one view for every kind of push, how it is reached from each page, and
// the notice when a push is complete, against a real in-process fleet server.
#include "FakeFleet.h"
#include "SealedScripts.h"
#include "TestMachines.h"
#include "FleetServer.h"
#include "../support/FleetServerTest.h"
#include "../support/Snap.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_ui/ConsoleWindow.h"

#include <set>
#include <QAbstractButton>
#include <QApplication>
#include <QClipboard>
#include <QHeaderView>
#include <QMenu>
#include <QSignalSpy>
#include <QTemporaryDir>
#include "Test.h"
#include "Fetch.h"
#include <QTest>
#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;
using results::Collector;
using results::Report;
using test::FakeFleet;

namespace {

QPalette darkPalette()
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(0x1e, 0x1e, 0x1e));
    p.setColor(QPalette::WindowText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Base, QColor(0x19, 0x19, 0x19));
    p.setColor(QPalette::AlternateBase, QColor(0x22, 0x22, 0x22));
    p.setColor(QPalette::Text, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Button, QColor(0x2a, 0x2a, 0x2a));
    p.setColor(QPalette::ButtonText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Highlight, QColor(0x33, 0x8c, 0xed));
    p.setColor(QPalette::PlaceholderText, QColor(0x9c, 0x9c, 0x9c));
    return p;
}

// A view showing what a collector found out about a fake fleet.
struct Shown {
    FakeFleet fleet;
    std::unique_ptr<Collector> collector;
    ResultsView view;
    void show(const Collector::Request &r)
    {
        collector = std::make_unique<Collector>(fleet.get(), r);
        view.resize(1000, 660);
        view.setStyleSheet(ui_style::styleSheet(view.palette()));
        view.show();
        again();
    }
    void again()
    {
        fleet.round(*collector);
        view.setReport(collector->report(), collector->texts(), QString::fromStdString(collector->problem()));
        settle();
    }
    void settle() { UPDRAFT_TRY(!view.working(), 20000); }
    int groupRow(const QString &text) const
    {
        for (int i = 0; i < view.groupTable()->rowCount(); ++i) if (view.groupTable()->item(i, 1)->text().contains(text)) return i;
        return -1;
    }
    void snapBoth(const QString &name)
    {
        updraft::test::snap(&view, name + "-light");
        const QPalette light = qApp->palette();
        qApp->setPalette(darkPalette());
        view.setStyleSheet(ui_style::styleSheet(qApp->palette()));
        settle();
        updraft::test::snap(&view, name + "-dark");
        qApp->setPalette(light);
        view.setStyleSheet(ui_style::styleSheet(light));
    }
};

// A real server with some machines, and the console connected to it.
class Rig {
public:
    FleetServer server;
    base::Crypto::KeyPair keys = base::Crypto::generateKeyPair();
    QtFleetClient client;
    ConsoleWindow window;
    std::int64_t serial = 0;
    int count;                           // of machines
    std::set<std::string> scripts;   // whose output is encrypted
    QList<notify::Notification> notices;

    static FleetServer::Options options() { FleetServer::Options o; o.http.port = 0; o.adminToken = "admin"; return o; }
    explicit Rig(int machines) : server(options()), window(&client), count(machines)
    {
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        for (int i = 0; i < machines; ++i)
            report(*Json::parse(R"({"type":"telemetry","machine":")" + id(i) + R"(","platform":"linux-x64","agent":"1.0","label":"web)" + std::to_string(i) + R"(","host_groups":[")" + (i < 2 ? "lab" : "prod") + R"("],"facts":{}})"));
        QObject::connect(&window, &ConsoleWindow::notificationRaised, &window, [this](const notify::Notification &n) { notices << n; });
        window.resize(1240, 860);
        window.show();
        REQUIRE(client.setServer(QUrl(QString::fromStdString(url())), "admin").isEmpty());
        UPDRAFT_TRY((refresh(), client.machines().size() == machines), 20000);
    }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(server.port()); }
    static std::string id(int n) { return "00112233aabbcc0" + std::to_string(n); }
    void refresh() { client.refresh(); ::updraft::test::Wait::wait(30); }
    void report(const Json &entry) const
    {
        Json list = Json::Array{};
        list.push(entry);
        const auto a = test::Fetch::run("POST", url() + "/v1/report", "", Json().set("reports", std::move(list)).dump());
        REQUIRE_MESSAGE((*Json::parse(a.body))["accepted"].asInt() == 1, a.body);
    }
    std::string send(fleet::CommandAction action, const std::function<void(fleet::Command &)> &change = {})
    {
        fleet::Command c;
        c.serial = ++serial;
        c.id = "cmd-" + std::to_string(serial);
        c.issued = base::Time::now() - std::chrono::minutes(1);
        c.expires = base::Time::now() + std::chrono::hours(1);
        c.action = action;
        c.allMachines = true;
        c.script.interpreter = "sh";
        c.script.body = "echo hi\n";
        c.account = "alex";
        if (change) change(c);
        if (action == fleet::CommandAction::RunScript) {   // names its machines, as the console does before it encrypts
            const int n = c.allMachines ? count : c.hostGroups.empty() ? 0 : 2;
            for (int i = 0; i < n; ++i) c.machines.push_back(id(i));
            c.allMachines = false;
            c.hostGroups.clear();
            scripts.insert(c.id);
        }
        const auto a = test::Fetch::run("POST", url() + "/admin/commands", "admin", fleet::CommandSigner::sign(c.action == fleet::CommandAction::RunScript ? test::SealedScripts::unread(c, keys.secretKey) : c, keys.secretKey));
        REQUIRE_MESSAGE(a.status == 200, a.body);
        return c.id;
    }
    void finish(const std::string &command, int n, int exitCode, const std::string &text)
    {
        if (scripts.contains(command)) {
            test::SealedScripts::Ran ran{command, id(n), test::TestMachines::secretOf(server, id(n)), {keys.publicKey}};
            report(ran.says("out", text));
            report(ran.ends(exitCode == 0 ? "applied" : "failed"));
        } else {
            report(Json().set("machine", id(n)).set("command", command).set("type", "command_output").set("seq", 1).set("stream", "out").set("data", text));
        }
        report(Json().set("machine", id(n)).set("command", command).set("type", "command_result").set("outcome", exitCode == 0 ? "applied" : "failed").set("code", exitCode == 0 ? "" : "exit")
                   .set("final", true).set("exit_code", exitCode).set("timed_out", false).set("bytes", std::int64_t(text.size())).set("truncated", false).set("checks", Json(Json::Array{})));
    }
    ResultsWindow *opened() { ResultsWindow *w = window.resultsDesk()->window(); REQUIRE(w); UPDRAFT_TRY(!w->view()->report().rows.empty() && !w->view()->working(), 20000); return w; }
};

} // namespace

class TstResultsView {
public:
    void aScriptIsGroupedSearchedAndCompared()
    {
        Shown s;
        s.fleet.addMachines(45);
        s.fleet.all("cmd-1");
        const std::string usual = "checking disk\nroot 41% used\nall good\n";
        for (int i = 0; i < 41; ++i) s.fleet.done("cmd-1", i, 0, usual, {}, 3 + i % 4);
        s.fleet.done("cmd-1", 41, 1, "checking disk\nroot 97% used\nTOO FULL\n", "disk: 97%\n", 9);
        s.fleet.state("cmd-1", 42, "applied", "started", false);
        s.fleet.state("cmd-1", 43, "refused", "scripts-off", true);
        s.fleet.machines[44].presence = "Offline";
        s.show({{"cmd-1"}, std::nullopt, true});
        ResultsView &v = s.view;
        UPDRAFT_COMPARE(v.progress()->text(), QString("Partial: 43 of 45 finished, 1 running, 1 no answer"));
        REQUIRE(v.summaryText()->toPlainText().contains("Exit codes: 0 on 41, 1 on 1"));
        v.tabs()->setCurrentIndex(ResultsView::GroupsTab);
        UPDRAFT_COMPARE(v.groupTable()->item(0, 1)->text(), QString("41 machines printed the same"));
        UPDRAFT_COMPARE(v.groupText()->toPlainText(), QString::fromStdString(usual));
        REQUIRE(s.groupRow("No answer (offline)") >= 0);
        REQUIRE(s.groupRow("Refused (scripts-off)") >= 0);
        const int odd = s.groupRow("1 machine printed this");
        v.groupTable()->selectRow(odd);
        REQUIRE(v.groupText()->toPlainText().contains("--- stderr ---\ndisk: 97%"));
        v.differenceBox()->setChecked(true);
        REQUIRE(v.groupText()->toPlainText().contains("-root 41% used"));
        REQUIRE(v.groupText()->toPlainText().contains("+TOO FULL"));
        s.snapBoth("fleet-43-results-groups");
        // all output is searched, and names; the filters go together
        v.search()->setText("too full");
        s.settle();
        UPDRAFT_COMPARE(v.visibleRows().size(), std::size_t(1));
        REQUIRE(v.note()->text().contains("Showing 1 of 45 machines."));
        v.search()->setText("web00");
        s.settle();
        UPDRAFT_COMPARE(v.visibleRows().size(), std::size_t(9));
        v.search()->clear();
        v.outcomeFilter()->setCurrentIndex(v.outcomeFilter()->findText("Refused"));
        s.settle();
        UPDRAFT_COMPARE(v.visibleRows().size(), std::size_t(1));
        v.tabs()->setCurrentIndex(ResultsView::MachinesTab);
        REQUIRE(v.machineText()->toPlainText().contains("Refused (scripts-off): it has no output."));
        v.outcomeFilter()->setCurrentIndex(0);
        s.settle();
        UPDRAFT_COMPARE(v.machineTable()->rowCount(), 45);
        v.machineTable()->selectRow(42);
        REQUIRE(v.machineText()->toPlainText().contains("Not finished"));   // never an empty pane
        s.snapBoth("fleet-44-results-machines");
        // machine by machine it copies, and in groups it copies those
        REQUIRE(v.text().contains("== web042 (000000"));
        v.tabs()->setCurrentIndex(ResultsView::GroupsTab);
        v.copyButton()->click();
        REQUIRE(QGuiApplication::clipboard()->text().contains("PARTIAL: 43 of 45 finished"));
        REQUIRE(QGuiApplication::clipboard()->text().contains("== 41 machines printed the same =="));
        // what is ignored is said
        v.blanksBox()->setChecked(true);
        v.namesBox()->setChecked(true);
        s.settle();
        REQUIRE(v.note()->text().contains("Ignoring trailing blanks, machine names"));
        // the last ones answer
        for (const int i : {42, 44}) s.fleet.done("cmd-1", i, 0, usual);
        s.again();
        UPDRAFT_COMPARE(v.progress()->text(), QString("All 45 finished: 43 succeeded, 1 failed, 1 refused"));
        UPDRAFT_COMPARE(v.groupTable()->item(0, 0)->text(), QString("43"));
    }

    void savingWritesWhatIsShown()
    {
        Shown s;
        s.fleet.addMachines(3);
        s.fleet.all("cmd-1");
        for (int i = 0; i < 3; ++i) s.fleet.done("cmd-1", i, i, "{\"free\": " + std::to_string(i * 5) + ", \"os\": \"=x\"}\n");
        s.show({{"cmd-1"}, std::nullopt, true});
        REQUIRE(s.view.tabs()->isTabEnabled(ResultsView::TableTab));
        QTableWidget *t = s.view.valueTable();
        UPDRAFT_COMPARE(t->horizontalHeaderItem(1)->text(), QString("free"));
        t->sortItems(1, Qt::DescendingOrder);
        UPDRAFT_COMPARE(t->item(0, 1)->text(), QString("10"));               // as numbers, not as text
        UPDRAFT_COMPARE(t->item(0, 0)->text(), QString("web003"));
        s.view.tabs()->setCurrentIndex(ResultsView::TableTab);
        s.snapBoth("fleet-45-results-values");
        QTemporaryDir dir;
        QSignalSpy saved(&s.view, &ResultsView::saved);
        s.view.outcomeFilter()->setCurrentIndex(s.view.outcomeFilter()->findText("Failed"));
        s.settle();
        s.view.save(dir.filePath("r.csv"), results::ResultFile::Format::Csv);
        UPDRAFT_TRY(saved.size() == 1, 10000);
        REQUIRE(saved.first().first().toBool());
        REQUIRE(saved.first().last().toString().contains("readable only by you"));
        const QByteArray csv = updraft::test::readAll(dir.filePath("r.csv"));
        UPDRAFT_COMPARE(csv.count("\r\n"), qsizetype(3));                     // the header and the two that failed
        s.view.save(dir.filePath("no/such/dir.csv"), results::ResultFile::Format::Csv);
        UPDRAFT_TRY(saved.size() == 2, 10000);
        REQUIRE(!saved.last().first().toBool());
        s.fleet.done("cmd-1", 0, 0, "two\nlines\n");
        Shown other;
        other.fleet.addMachines(1);
        other.fleet.all("cmd-1");
        other.fleet.done("cmd-1", 0, 0, "two\nlines\x1b[31m<b>\n");
        other.show({{"cmd-1"}, std::nullopt, true});
        REQUIRE(!other.view.tabs()->isTabEnabled(ResultsView::TableTab));
        other.view.tabs()->setCurrentIndex(ResultsView::MachinesTab);
        UPDRAFT_COMPARE(other.view.machineText()->toPlainText(), QString("two\nlines<b>\n"));   // text, not markup, without the escape
    }

    // An install with a few failures: grouped by how it ended, with the log one click away.
    void installsAreGroupedByHowTheyEnded()
    {
        Shown s;
        s.fleet.addMachines(20);
        for (auto &m : s.fleet.machines) { m.product = "acme-app"; m.installed = "2.1.0"; }
        auto &c = s.fleet.all("cmd-1");
        c.action = "install";
        c.subject = "acme-app";
        c.version = "2.1.0";
        for (int i = 0; i < 20; ++i) {
            const bool bad = i >= 17;
            s.fleet.state("cmd-1", i, "applied", "", false);
            auto &r = c.results[FakeFleet::id(i)];
            r.fields.set("install", bad ? (i == 19 ? "rolledback" : "failed") : "succeeded");
            r.out = "Unpacking acme-app 2.1.0\nCopying 214 files\n";
            r.err = bad ? "[error] health check: port 8080 does not answer\n" : "";
            if (bad) s.fleet.machines[std::size_t(i)].installed = "2.0.0";
        }
        s.show({{"cmd-1"}, std::nullopt, true});
        ResultsView &v = s.view;
        UPDRAFT_COMPARE(v.title()->text(), QString("Install acme-app 2.1.0"));
        UPDRAFT_COMPARE(v.groupTable()->item(0, 1)->text(), QString("17 machines: Succeeded, on 2.1.0"));
        REQUIRE(s.groupRow("2 machines: Failed, on 2.0.0") >= 0);
        const int back = s.groupRow("1 machine: Failed (rolled back), on 2.0.0");
        REQUIRE(back >= 0);
        v.tabs()->setCurrentIndex(ResultsView::GroupsTab);
        v.groupTable()->selectRow(back);
        REQUIRE(v.groupText()->toPlainText().contains("port 8080 does not answer"));
        REQUIRE(!v.blanksBox()->isEnabled());                                  // nothing is grouped by output here
        s.snapBoth("fleet-46-results-install");
    }

    // A package push and a staged rollout through the console's own pages, with the server's real answers.
    void everyPageOpensTheSameView()
    {
        Rig r(4);
        const std::string packages = r.send(fleet::CommandAction::Packages, [](fleet::Command &c) { c.packages.op = fleet::Packages::Op::Install; c.packages.packages = {{"htop", ""}}; });
        for (int i = 0; i < 3; ++i) r.finish(packages, i, 0, "htop 3.3.0-4\n");
        r.finish(packages, 3, 1, "E: Unable to locate package htop\n");
        const std::string script = r.send(fleet::CommandAction::RunScript, [](fleet::Command &c) { c.allMachines = false; c.hostGroups = {"lab"}; });
        for (int i = 0; i < 2; ++i) r.finish(script, i, 0, "hi\n");
        UPDRAFT_TRY((r.refresh(), r.client.commands().size() == 2), 20000);

        // the Rollouts page: each push
        r.window.showPage(ConsoleWindow::RolloutsIdx);
        RolloutsPage *rollouts = r.window.rollouts();
        REQUIRE(!rollouts->resultsButton()->isEnabled());
        rollouts->table()->selectRow(1);
        rollouts->resultsButton()->click();
        ResultsWindow *w = r.opened();
        UPDRAFT_COMPARE(w->view()->title()->text(), QString("OS packages: install htop"));
        UPDRAFT_TRY(w->view()->progress()->text() == "All 4 finished: 3 succeeded, 1 failed", 10000);
        UPDRAFT_TRY(w->view()->groupTable()->rowCount() == 2 && w->view()->groupTable()->item(0, 1)->text() == "3 machines printed the same", 10000);
        w->view()->tabs()->setCurrentIndex(ResultsView::GroupsTab);
        updraft::test::snap(w, "fleet-47-results-packages-light");
        w->close();

        // Script history
        r.window.showPage(ConsoleWindow::ScriptsIdx);
        JobsView *jobs = r.window.scripts()->view();
        UPDRAFT_TRY(jobs->table()->rowCount() == 6, 20000);
        for (int i = 0; i < 6; ++i) if (jobs->table()->item(i, 2)->text() == "Script") { jobs->table()->selectRow(i); break; }
        jobs->resultsButton()->click();
        UPDRAFT_COMPARE(r.opened()->view()->report().pushes.at(0).id, script);
        UPDRAFT_COMPARE(r.opened()->view()->report().rows.size(), std::size_t(2));
        r.opened()->close();

        // the Machines page: what the selected ones share, and only their results
        const QStringList both{QString::fromStdString(Rig::id(1)), QString::fromStdString(Rig::id(2))};
        auto shared = ResultsDesk::shared(r.client.commands(), r.client.machines(), both);
        UPDRAFT_COMPARE(shared.size(), qsizetype(1));                          // the script was for the lab only
        REQUIRE(shared[0].title.startsWith("OS packages: install htop"));
        UPDRAFT_COMPARE(ResultsDesk::shared(r.client.commands(), r.client.machines(), {both[0]}).size(), qsizetype(2));
        r.window.showPage(ConsoleWindow::MachinesIdx);
        REQUIRE(!r.window.machines()->resultsButton()->isEnabled());
        r.window.machines()->table()->selectAll();
        REQUIRE(r.window.machines()->resultsButton()->isEnabled());
        updraft::test::snap(&r.window, "fleet-49-machines-actions-light");
        QTimer::singleShot(300, [&] {                                          // the menu of shared pushes
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            REQUIRE(menu);
            UPDRAFT_COMPARE(menu->actions().size(), qsizetype(1));
            menu->setActiveAction(menu->actions().first());
            QTest::keyClick(menu, Qt::Key_Return);
        });
        r.window.machines()->resultsButton()->click();
        UPDRAFT_COMPARE(r.opened()->view()->report().pushes.at(0).id, packages);
        r.opened()->view()->onlyMachines(both);
        UPDRAFT_TRY(!r.opened()->view()->working() && r.opened()->view()->visibleRows().size() == 2, 10000);
        r.opened()->close();

        // a clicked notice
        r.window.handleAction("results:" + QString::fromStdString(script));
        UPDRAFT_COMPARE(r.opened()->view()->report().pushes.at(0).id, script);
        r.opened()->close();
        r.window.handleAction("results:cmd-none");
        UPDRAFT_TRY(r.window.resultsDesk()->window()->view()->title()->text().contains("does not have that command"), 10000);
    }

    void aStagedRolloutIsShownAsItsPanelCountsIt()
    {
        Rig r(4);
        QTemporaryDir dir;
        r.window.setRolloutPlans(dir.path());
        rollout::Plan p;
        p.id = rollout::Plan::newId();
        p.name = "Fix the clocks";
        p.created = base::Time::now();
        p.server = rollout::Plan::canonicalServer(r.url());
        p.rings = {*rollout::PlanCodec::ringFromText("group:lab,soak=1h,min-results=1"), *rollout::PlanCodec::ringFromText("everyone")};
        rollout::CommandChange change;
        change.command.action = fleet::CommandAction::RunScript;
        change.command.script.interpreter = "sh";
        change.command.script.body = "echo hi\n";
        p.command = change;
        std::string cmds[2];
        for (int ring = 0; ring < 2; ++ring) {
            const std::vector<std::string> ids{Rig::id(ring * 2), Rig::id(ring * 2 + 1)};
            cmds[ring] = r.send(fleet::CommandAction::RunScript, [&](fleet::Command &c) { c.allMachines = false; c.machines = ids; });
            rollout::SignedRing s;
            s.at = base::Time::now();
            s.sends = {{cmds[ring], ids, true}};
            p.signedRings.push_back(s);
        }
        std::string why;
        publish::PlanStore store(dir.path().toStdString());
        REQUIRE_MESSAGE(store.save(&p, &why), why);
        r.finish(cmds[0], 0, 0, "hi\n");
        r.finish(cmds[0], 1, 0, "hi\n");
        r.finish(cmds[1], 2, 0, "hi\n");
        r.window.showPage(ConsoleWindow::RolloutsIdx);
        RolloutPlansPanel *panel = r.window.rolloutPlans()->panel();
        const QString id = QString::fromStdString(p.id);
        UPDRAFT_TRY((r.refresh(), r.window.rolloutPlans()->view(id) && r.window.rolloutPlans()->view(id)->seen), 20000);
        panel->select(id);
        panel->resultsButton()->click();
        ResultsWindow *w = r.opened();
        ResultsView *v = w->view();
        UPDRAFT_TRY(v->report().rings.size() == 2, 20000);
        const auto verdict = *r.window.rolloutPlans()->view(id)->verdict();
        for (std::size_t i = 0; i < 2; ++i) {
            UPDRAFT_COMPARE(v->report().rings[i].healthy, verdict.rings[i].healthy);
            UPDRAFT_COMPARE(v->report().rings[i].waiting, verdict.rings[i].waiting);
        }
        UPDRAFT_COMPARE(v->title()->text(), QString("Fix the clocks"));
        REQUIRE(v->ringFilter()->isVisible());
        UPDRAFT_COMPARE(v->ringFilter()->count(), 3);
        updraft::test::snap(w, "fleet-48-results-rollout-light");
        v->ringFilter()->setCurrentIndex(2);
        UPDRAFT_TRY(!v->working() && v->visibleRows().size() == 2, 10000);
        REQUIRE(v->summaryText()->toPlainText().contains("Ring 2"));
        REQUIRE(!v->summaryText()->toPlainText().contains("Ring 1"));
        REQUIRE(v->summaryText()->toPlainText().contains("1 waiting"));
        const QPalette light = qApp->palette();
        qApp->setPalette(darkPalette());
        v->ringFilter()->setCurrentIndex(0);
        ::updraft::test::Wait::wait(400);
        updraft::test::snap(w, "fleet-48-results-rollout-dark");
        qApp->setPalette(light);
        w->close();
    }

    // Said once, when every machine has answered, with the counts and none of the output.
    void aFinishedPushIsAnnouncedOnce()
    {
        Rig r(3);
        const std::string cmd = r.send(fleet::CommandAction::RunScript);
        const std::string single = r.send(fleet::CommandAction::RunScript, [](fleet::Command &c) { c.allMachines = false; c.machines = {Rig::id(0)}; });
        UPDRAFT_TRY((r.refresh(), r.client.commands().size() == 2), 20000);
        r.finish(cmd, 0, 0, "the secret is hunter22\n");
        r.finish(cmd, 1, 2, "the secret is hunter22\n");
        r.finish(single, 0, 0, "x\n");
        for (int i = 0; i < 5; ++i) r.refresh();
        const auto mine = [&] { int n = 0; for (const auto &x : r.notices) n += x.category == FleetEvents::kResults; return n; };
        UPDRAFT_COMPARE(mine(), 0);
        r.finish(cmd, 2, 0, "ok\n");
        UPDRAFT_TRY((r.refresh(), mine() == 1), 20000);
        for (int i = 0; i < 5; ++i) r.refresh();
        UPDRAFT_COMPARE(mine(), 1);                                            // and one machine is not worth a word
        for (const auto &n : r.notices) {
            if (n.category != FleetEvents::kResults) continue;
            UPDRAFT_COMPARE(n.title, QString("Script: finished on 3 machines"));
            UPDRAFT_COMPARE(n.body, QString("2 succeeded, 1 failed"));
            REQUIRE(!(n.title + n.body).contains("secret"));
            UPDRAFT_COMPARE(n.action, "results:" + QString::fromStdString(cmd));
        }
        // a console that starts later has no news about it
        QtFleetClient late;
        ResultsDesk desk(&late, nullptr);
        QSignalSpy spy(&desk, &ResultsDesk::notificationRaised);
        REQUIRE(late.setServer(QUrl(QString::fromStdString(r.url())), "admin").isEmpty());
        for (int i = 0; i < 8; ++i) { late.refresh(); ::updraft::test::Wait::wait(50); }
        REQUIRE(late.commands().size() == 2);
        UPDRAFT_COMPARE(spy.size(), qsizetype(0));
        // an install that has only been taken is not finished
        REQUIRE(!ResultsDesk::looksComplete({{"applied", 3}, {"open", 2}}, 3));
        REQUIRE(ResultsDesk::looksComplete({{"applied", 3}, {"open", 0}}, 3));
        REQUIRE(!ResultsDesk::looksComplete({{"applied", 2}}, 3));
        REQUIRE(ResultsDesk::looksComplete({{"applied", 0}, {"expired", true}}, 3));
    }

    void everyControlHasAName()
    {
        ResultsView v;
        for (auto *w : v.findChildren<QWidget *>()) {
            const bool control = qobject_cast<QAbstractButton *>(w) || qobject_cast<QComboBox *>(w) || qobject_cast<QLineEdit *>(w) || qobject_cast<QAbstractItemView *>(w) || qobject_cast<QPlainTextEdit *>(w);
            const QByteArray type = w->metaObject()->className();
            if (!control || qobject_cast<QHeaderView *>(w) || type == "QComboBoxListView" || type == "QLineEditIconButton" || type == "QTableCornerButton" || type == "QToolButton") continue;
            REQUIRE_MESSAGE(!w->accessibleName().isEmpty(), type.toStdString());
        }
    }
};

UPDRAFT_CASE(TstResultsView, aScriptIsGroupedSearchedAndCompared)
UPDRAFT_CASE(TstResultsView, savingWritesWhatIsShown)
UPDRAFT_CASE(TstResultsView, installsAreGroupedByHowTheyEnded)
UPDRAFT_CASE(TstResultsView, everyPageOpensTheSameView)
UPDRAFT_CASE(TstResultsView, aStagedRolloutIsShownAsItsPanelCountsIt)
UPDRAFT_CASE(TstResultsView, aFinishedPushIsAnnouncedOnce)
UPDRAFT_CASE(TstResultsView, everyControlHasAName)
