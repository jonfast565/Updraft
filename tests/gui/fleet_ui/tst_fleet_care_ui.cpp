// Looking after a fleet in the console (offscreen), against a real in-process fleet server.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../../accounts/AccountsServer.h"
#include "../support/Snap.h"
#include "../support/FleetServerTest.h"
#include "FleetServer.h"
#include "Fetch.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/ExceptionDialog.h"
#include "updraft/fleet_ui/MachineAboutDialog.h"
#include "updraft/fleet_ui/SignInDialog.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/results/FleetCsv.h"

#include <QApplication>
#include <QAbstractButton>
#include <QCompleter>
#include <QFile>
#include <QJsonDocument>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTimer>
#include "Test.h"
#include <QTest>
#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Json;

namespace {

QPalette darkPalette()
{
    QPalette p;
    const std::pair<QPalette::ColorRole, QColor> colors[] = {{QPalette::Window, "#1e1e1e"}, {QPalette::WindowText, "#efefef"}, {QPalette::Base, "#191919"}, {QPalette::Text, "#efefef"},
                                                            {QPalette::Button, "#2a2a2a"}, {QPalette::ButtonText, "#efefef"}, {QPalette::Highlight, "#338ced"}, {QPalette::PlaceholderText, "#9c9c9c"}};
    for (const auto &[role, color] : colors) p.setColor(role, color);
    return p;
}

// A window in both palettes: <name>-light and <name>-dark.
void snapBoth(QWidget *w, const QString &name)
{
    if (qEnvironmentVariable("UPDRAFT_SCREENSHOTS").isEmpty()) return;
    test::snap(w, name + "-light");
    const QPalette light = qApp->palette();
    qApp->setPalette(darkPalette());
    test::snap(w, name + "-dark");
    qApp->setPalette(light);
}

const QString kLow = "0123456789abcdef", kRoomy = "fedcba9876543210", kSilent = "1234123412341234";

// A server with three machines and a console looking at it.
struct World {
    QTemporaryDir dir;
    std::unique_ptr<FleetServer> server;
    QtFleetClient client;
    std::unique_ptr<ConsoleWindow> w;

    World()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        o.dataFile = file();
        server = std::make_unique<FleetServer>(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(*server, &err), qPrintable(err));
        report(kLow, "Build Mac", R"({"disk.free_gb":4,"os.version":"macOS 27.2"})");
        report(kRoomy, "Front desk", R"({"disk.free_gb":400,"os.version":"macOS 27.1"})");
        report(kSilent, "Lobby", R"({"cpu.percent":3})");
        w = std::make_unique<ConsoleWindow>(&client);
        w->show();
        REQUIRE(client.setServer(QUrl(QString::fromStdString(base())), "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY_COMPARE(w->machines()->model()->rowCount(), 3, 10000);
        w->showPage(ConsoleWindow::MachinesIdx);
    }
    std::string file() const { return dir.filePath("fleet.sqlite").toStdString(); }
    // Lets a machine's last report grow old, behind the server's back.
    void lastSeenDaysAgo(const QString &machine, int days) const
    {
        std::string err;
        const auto db = db::Database::open("sqlite://" + file(), &err);
        REQUIRE_MESSAGE(db, err);
        REQUIRE(db->execute("UPDATE machine_telemetry SET received = ? WHERE machine = ?", {base::Time::toIso(base::Time::now() - std::chrono::days(days)), machine.toStdString()}));
    }
    std::string base() const { return "http://127.0.0.1:" + std::to_string(server->port()); }
    test::Fetch::Answer call(const std::string &method, const std::string &path, const std::string &body = {}) const { return test::Fetch::run(method, base() + path, "admin", body); }
    void report(const QString &id, const std::string &label, const std::string &facts) const
    {
        const std::string body = R"({"reports":[{"type":"telemetry","machine":")" + id.toStdString() + R"(","platform":"macos-arm64","agent":"1.2.0","label":")" + label
                               + R"(","host_groups":["lab"],"facts":)" + facts + "}]}";
        UPDRAFT_COMPARE(call("POST", "/v1/report", body).status, 200);
    }
};

} // namespace

class TstFleetCareUi : public QObject {
public:
    void aConditionNarrowsTheMachines()
    {
        World world;
        MachinesPage *page = world.w->machines();
        page->conditionEdit()->setPlainText("disk.free < 10 GB");
        UPDRAFT_TRY_COMPARE(page->matchesLabel()->text(), QString("1 matches, 1 can't tell"), 10000);
        UPDRAFT_COMPARE(page->proxy()->rowCount(), 1);
        page->table()->selectAll();
        UPDRAFT_COMPARE(page->selectedIds(), QStringList{kLow});
        REQUIRE(page->pushButton()->isEnabled());
        snapBoth(world.w.get(), "care-1-condition");

        // asked again when the machines change, without anybody typing
        world.report(kSilent, "Lobby", R"({"disk.free_gb":2})");
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(page->matchesLabel()->text(), QString("2 match"), 10000);

        // a mistake lists nothing: a selection never outlives the condition that chose it
        page->conditionEdit()->setPlainText("disk.free < 10");
        QTest::keyClick(page->conditionEdit(), Qt::Key_Return);
        REQUIRE_MESSAGE(page->matchesLabel()->text().startsWith("Column "), qPrintable(page->matchesLabel()->text()));
        UPDRAFT_COMPARE(page->proxy()->rowCount(), 0);
        REQUIRE(!page->pushButton()->isEnabled());
        UPDRAFT_COMPARE(page->conditionEdit()->toPlainText(), QString("disk.free < 10"));   // Return searches, it adds no line
        snapBoth(world.w.get(), "care-2-condition-mistake");
        page->conditionEdit()->clear();
        UPDRAFT_TRY_COMPARE(page->proxy()->rowCount(), 3, 5000);
        REQUIRE(page->matchesLabel()->isHidden());
    }

    void aServerThatIgnoresTheConditionIsNotBelieved()
    {
        MachinesPage page;
        page.setMachines({QJsonObject{{"id", kLow}, {"label", "A"}}, QJsonObject{{"id", kRoomy}, {"label", "B"}}});
        page.conditionEdit()->setPlainText("disk.free < 10 GB");
        QTest::keyClick(page.conditionEdit(), Qt::Key_Return);
        UPDRAFT_COMPARE(page.proxy()->rowCount(), 0);   // nothing until the server has answered
        page.setSearchProblem("too old");
        UPDRAFT_COMPARE(page.proxy()->rowCount(), 0);
        page.setMatches({kRoomy}, 0);
        UPDRAFT_COMPARE(page.proxy()->rowCount(), 1);
    }

    void tagsAndNotesAreShownFilteredAndEdited()
    {
        World world;
        MachinesPage *page = world.w->machines();
        REQUIRE(page->tagFilter()->isHidden());   // no machine has one: no column and no filter
        REQUIRE(page->table()->isColumnHidden(MachinesModel::Tags));
        UPDRAFT_COMPARE(world.call("PUT", "/admin/machines/" + kLow.toStdString() + "/about", R"({"tags":["lab","vip"],"note":"Under the front desk"})").status, 200);
        world.client.refresh();
        UPDRAFT_TRY(!page->tagFilter()->isHidden(), 10000);
        REQUIRE(!page->table()->isColumnHidden(MachinesModel::Tags));
        page->selectMachine(kLow);
        UPDRAFT_TRY_COMPARE(page->aboutLabel()->text(), QString("#lab  #vip\nUnder the front desk"), 10000);
        snapBoth(world.w.get(), "care-3-tags");
        page->tagFilter()->setCurrentText("vip");
        UPDRAFT_COMPARE(page->proxy()->rowCount(), 1);
        page->tagFilter()->setCurrentIndex(0);
        page->search()->setText("front desk");   // the note of one, the name of another
        UPDRAFT_COMPARE(page->proxy()->rowCount(), 2);
        page->search()->clear();

        // the dialog opened by the button, saved to the server
        page->table()->clearSelection();
        page->selectMachine(kRoomy);
        QTimer::singleShot(0, [&] {
            auto *dlg = qobject_cast<MachineAboutDialog *>(QApplication::activeModalWidget());
            REQUIRE(dlg != nullptr);
            dlg->tags()->setText("Office");
            dlg->note()->setPlainText("Second floor");
            snapBoth(dlg, "care-4-tags-dialog");
            dlg->accept();
        });
        page->tagsButton()->click();
        UPDRAFT_TRY_COMPARE(page->aboutLabel()->text(), QString("#office\nSecond floor"), 10000);
    }

    void aFailingMachineIsExceptedForAWhile()
    {
        World world;
        REQUIRE(world.call("PUT", "/admin/rules", R"({"rules":[{"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10}]})").status == 200);
        world.client.refresh();
        CompliancePage *page = world.w->compliance();
        UPDRAFT_TRY_COMPARE(page->rulesTable()->rowCount(), 1, 10000);
        world.w->showPage(ConsoleWindow::ComplianceIdx);
        page->rulesTable()->selectRow(0);
        UPDRAFT_COMPARE(page->failingTable()->rowCount(), 1);
        REQUIRE(!page->exceptedTable()->isVisible());
        REQUIRE(!page->exceptButton()->isEnabled());
        page->failingTable()->selectRow(0);
        QTimer::singleShot(0, [&] {
            auto *dlg = qobject_cast<ExceptionDialog *>(QApplication::activeModalWidget());
            REQUIRE(dlg != nullptr);
            dlg->accept();
            UPDRAFT_COMPARE(dlg->problem()->text(), QString("Say why."));   // and it stays open
            snapBoth(dlg, "except-1-dialog-problem");
            dlg->reason()->setText("New disk ordered, ticket 4711");
            dlg->accept();
        });
        page->exceptButton()->click();
        UPDRAFT_TRY_COMPARE(page->exceptedTable()->rowCount(), 1, 10000);
        REQUIRE(page->exceptedTable()->isVisible());
        UPDRAFT_COMPARE(page->failingTable()->rowCount(), 0);
        REQUIRE(!page->fixButton()->isEnabled());
        UPDRAFT_COMPARE(page->rulesTable()->item(0, 5)->text(), QString("33%"));   // one of three passes, one cannot tell
        snapBoth(world.w.get(), "except-2-page");
        UPDRAFT_TRY_COMPARE(MachinesModel::complianceText(world.w->machines()->model()->machineAt(world.w->machines()->model()->rowOfId(kLow))), QString("Excepted"), 10000);

        page->exceptedTable()->selectRow(0);
        world.client.refresh();   // what is selected stays selected
        QTest::qWait(300);
        REQUIRE(page->endExceptionButton()->isEnabled());
        page->endExceptionButton()->click();
        UPDRAFT_TRY_COMPARE(page->failingTable()->rowCount(), 1, 10000);
    }

    void aPushGoesToTheChosenOrToAllThatFail()
    {
        CompliancePage page;
        page.setData(QJsonDocument::fromJson(R"({"rules":[{"id":"disk","title":"Disk","pass":0,"fail":2,"unknown":0,"failing":[{"machine":"aa"},{"machine":"bb"}]}]})").object());
        page.rulesTable()->selectRow(0);
        QStringList pushed;
        QObject::connect(&page, &CompliancePage::fixRequested, &page, [&](const QStringList &ids) { pushed = ids; });
        page.fixButton()->click();
        UPDRAFT_COMPARE(pushed, (QStringList{"aa", "bb"}));
        page.failingTable()->selectRow(1);
        page.fixButton()->click();
        UPDRAFT_COMPARE(pushed, QStringList{"bb"});
    }

    void complianceIsDrawnByDay()
    {
        World world;
        REQUIRE(world.call("PUT", "/admin/rules", R"({"rules":[{"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10}]})").status == 200);
        std::string err;
        const auto db = db::Database::open("sqlite://" + world.file(), &err);
        REQUIRE_MESSAGE(db, err);
        const QDate today = QDateTime::currentDateTimeUtc().date();
        for (int ago = 40; ago > 0; --ago)
            if (ago < 12 || ago > 18)   // a week the server was off
                REQUIRE(db->execute("INSERT INTO compliance_days(rule, day, passed, failed, unknown, excepted) VALUES (?,?,?,?,?,?)",
                                    {"disk", today.addDays(-ago).toString(Qt::ISODate).toStdString(), std::int64_t(100 - ago), std::int64_t(ago), std::int64_t(ago % 5), std::int64_t(0)}));
        world.client.refresh();
        Sparkline *all = world.w->overview()->history();
        UPDRAFT_TRY_COMPARE(all->samples().size(), qsizetype(33), 10000);
        world.w->showPage(ConsoleWindow::OverviewIdx);
        REQUIRE(all->isVisible());
        snapBoth(world.w.get(), "history-1-overview");
        CompliancePage *page = world.w->compliance();
        UPDRAFT_TRY_COMPARE(page->rulesTable()->rowCount(), 1, 10000);
        world.w->showPage(ConsoleWindow::ComplianceIdx);
        REQUIRE(!page->history()->isVisible());
        page->rulesTable()->selectRow(0);
        UPDRAFT_TRY(page->history()->isVisible(), 10000);
        const Sparkline *line = page->history();
        const double day = line->pointAt(1).x() - line->pointAt(0).x();   // 40 days ago, 39 days ago
        REQUIRE(std::abs(line->pointAt(22).x() - line->pointAt(21).x() - 8 * day) < 0.5);   // 19 and 11 days ago: the gap keeps its width
        snapBoth(world.w.get(), "history-2-rule");
    }

    // The box that asks whether to forget: looked at, then answered.
    static void answerForget(const QString &button, bool snap)
    {
        QTimer::singleShot(0, [=] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            REQUIRE(box != nullptr);
            REQUIRE_MESSAGE(box->text().contains("Build Mac"), qPrintable(box->text()));
            if (snap) snapBoth(box, "forget-2-question");
            for (QAbstractButton *b : box->buttons()) if (b->text().remove(u'&') == button) return b->click();
            REQUIRE_MESSAGE(false, qPrintable(button));
        });
    }

    void aMachineThatIsGoneIsForgotten()
    {
        World world;   // the shared token: refused before anything is asked
        world.lastSeenDaysAgo(kLow, 60);
        world.client.refresh();
        MachinesPage *page = world.w->machines();
        UPDRAFT_TRY_COMPARE(page->model()->machineAt(page->model()->rowOfId(kLow)).value(u"presence").toString(), QString("Offline"), 10000);
        page->selectMachine(kRoomy);
        REQUIRE(!page->forgetButton()->isVisible());   // it is online
        page->table()->clearSelection();
        page->selectMachine(kLow);
        REQUIRE(page->forgetButton()->isVisible());
        page->forgetButton()->click();
        REQUIRE_MESSAGE(world.w->banner()->text().contains("Sign in as an admin"), qPrintable(world.w->banner()->text()));

        test::AccountsServer s(world.dir.filePath("accounts.sqlite").toStdString());
        s.start();
        s.add("alice", accounts::Role::Admin);
        for (const QString &id : {kLow, kRoomy})
            UPDRAFT_COMPARE(s.call("POST", "/v1/report", "", *Json::parse(R"({"reports":[{"type":"telemetry","machine":")" + id.toStdString() + R"(","label":")" + (id == kLow ? "Build Mac" : "Front desk") + R"(","facts":{"disk.free_gb":4}}]})")).status, 200);
        std::string err;
        const auto db = db::Database::open("sqlite://" + world.dir.filePath("accounts.sqlite").toStdString(), &err);
        REQUIRE_MESSAGE(db, err);
        REQUIRE(db->execute("UPDATE machine_telemetry SET received = ? WHERE machine = ?", {base::Time::toIso(base::Time::now() - std::chrono::days(60)), kLow.toStdString()}));
        QtFleetClient client;
        secret_store::MemoryStore store;
        ConsoleWindow w(&client);
        w.session()->setStore(&store);
        w.show();
        w.session()->askToSignIn(QUrl(QString::fromStdString(s.base())));
        w.session()->dialog()->userEdit()->setText("alice");
        w.session()->dialog()->passwordEdit()->setText(test::AccountsServer::kPassword);
        w.session()->dialog()->signInButton()->click();
        UPDRAFT_TRY_COMPARE(w.machines()->model()->rowCount(), 2, 10000);
        UPDRAFT_TRY(!w.session()->dialog(), 5000);
        w.showPage(ConsoleWindow::MachinesIdx);
        w.machines()->selectMachine(kLow);
        UPDRAFT_TRY(w.machines()->findings()->isVisible() && w.machines()->forgetButton()->isVisible(), 5000);
        snapBoth(&w, "forget-1-page");
        answerForget("Cancel", true);
        w.machines()->forgetButton()->click();
        QTest::qWait(200);
        UPDRAFT_COMPARE(w.machines()->model()->rowCount(), 2);
        answerForget("Forget", false);
        w.machines()->forgetButton()->click();
        UPDRAFT_TRY_COMPARE(w.machines()->model()->rowCount(), 1, 10000);
        UPDRAFT_COMPARE(w.machines()->currentId(), QString());
        UPDRAFT_COMPARE(w.machines()->inspectorTitle()->text(), QString("Select a machine"));
        REQUIRE(!w.machines()->forgetButton()->isVisible());

        // two at once, and one came back meanwhile: the notice says what became of each
        const auto report = [&](const QString &id, const char *label) {
            UPDRAFT_COMPARE(s.call("POST", "/v1/report", "", *Json::parse(R"({"reports":[{"type":"telemetry","machine":")" + id.toStdString() + R"(","label":")" + label + R"(","facts":{"disk.free_gb":4}}]})")).status, 200);
        };
        report(kLow, "Build Mac");
        const std::string old = base::Time::toIso(base::Time::now() - std::chrono::days(60));
        REQUIRE(db->execute("UPDATE machine_telemetry SET received = ?", {old}));
        client.refresh();
        UPDRAFT_TRY_COMPARE(w.machines()->model()->rowCount(), 2, 10000);
        UPDRAFT_TRY(w.machines()->model()->machineAt(0).value(u"presence").toString() == u"Offline" && w.machines()->model()->machineAt(1).value(u"presence").toString() == u"Offline", 10000);
        w.machines()->table()->selectAll();
        QTimer::singleShot(0, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            REQUIRE(box != nullptr);
            REQUIRE(box->text().contains("2 machines"));
            report(kRoomy, "Front desk");
            for (QAbstractButton *b : box->buttons()) if (b->text().remove(u'&') == "Forget") return b->click();
        });
        w.machines()->forgetButton()->click();
        UPDRAFT_TRY(w.banner()->text().startsWith("Forgot 1 of 2. Front desk: Only a machine that is offline"), 10000);
        UPDRAFT_TRY_COMPARE(w.machines()->model()->rowCount(), 1, 10000);
    }

    void theMachinesShownAreExported()
    {
        World world;
        MachinesPage *page = world.w->machines();
        REQUIRE((page->exportButton()->isEnabled() && world.w->compliance()->exportButton()->isEnabled()));
        page->search()->setText("Front");
        UPDRAFT_COMPARE(page->shown().size(), 1);
        UPDRAFT_COMPARE(page->shown()[0].toObject().value(u"id").toString(), kRoomy);
        page->search()->clear();
        page->table()->sortByColumn(MachinesModel::Name, Qt::DescendingOrder);
        UPDRAFT_COMPARE(page->shown()[0].toObject().value(u"label").toString(), QString("Lobby"));   // as the table has it
        REQUIRE(world.call("PUT", "/admin/rules", R"({"rules":[{"id":"disk","title":"Disk","fact":"disk.free_gb","op":"ge","value":10}]})").status == 200);
        world.client.refresh();
        UPDRAFT_TRY(page->shown()[2].toObject().value(u"compliance").toObject().value(u"fail").toInt() == 1, 10000);
        const std::string csv = results::FleetCsv::machines(QtJson::fromQt(page->shown()));   // numbers come through Qt's JSON
        REQUIRE_MESSAGE((csv.find("\"Build Mac\"") != std::string::npos && csv.find("\"0\",\"1\",\"0\",\"0\"\r\n") != std::string::npos), csv);
        const QString path = world.dir.filePath("machines.csv");
        world.w->saveCsv(path, "a,b\r\n");
        REQUIRE(world.w->banner()->text().contains("readable only by you"));
        UPDRAFT_COMPARE(QFile::permissions(path) & (QFileDevice::ReadGroup | QFileDevice::ReadOther), QFileDevice::Permissions());
        world.w->saveCsv(world.dir.filePath("no/such/folder/x.csv"), "a");
        REQUIRE(world.w->banner()->text().contains("Couldn't save it"));
    }

    void aSleepingMachineIsWokenThroughAnother()
    {
        World world;
        MachinesPage *page = world.w->machines();
        QTemporaryDir keys;
        QFile key(keys.filePath("key"));
        REQUIRE(key.open(QIODevice::WriteOnly));
        key.write(QByteArray::fromStdString(base::Crypto::toBase64(base::Crypto::generateKeyPair().secretKey)));
        key.close();
        QStringList asked;
        world.w->setKeyPrompt([&](const QString &summary, const QString &) { asked << summary; return key.fileName(); });
        page->selectMachine(kSilent);
        REQUIRE(!page->wakeButton()->isEnabled());   // it is online
        world.lastSeenDaysAgo(kSilent, 30);
        world.client.refresh();
        UPDRAFT_TRY(page->wakeButton()->isEnabled(), 10000);

        page->wakeButton()->click();
        UPDRAFT_TRY_COMPARE(world.w->banner()->text(), QString("Lobby has not reported how to wake it (report.wake)."), 10000);
        REQUIRE(asked.isEmpty());
        snapBoth(world.w.get(), "wake-1-missing");

        const auto wakeable = [&](const QString &id, const char *macs, const char *send) {
            UPDRAFT_COMPARE(world.call("POST", "/v1/report", R"({"reports":[{"type":"machine_wake","machine":")" + id.toStdString() + R"(","network":"office","macs":)" + macs + R"(,"send":)" + send + "}]}").status, 200);
        };
        wakeable(kSilent, R"(["a4:83:e7:01:02:03"])", "false");
        wakeable(kLow, "[]", "true");
        page->wakeButton()->click();
        UPDRAFT_TRY(world.w->banner()->text().endsWith("Waiting for Lobby to report."), 10000);
        UPDRAFT_COMPARE(asked, QStringList{"Wake Lobby through Build Mac."});
        snapBoth(world.w.get(), "wake-2-sent");
        const auto sent = world.call("GET", "/admin/commands").body;
        REQUIRE_MESSAGE(sent.find("\"wake\"") != std::string::npos, sent);

        // on two networks: one question, one command for each
        const QString den = "00000000000000d1";
        UPDRAFT_COMPARE(world.call("POST", "/v1/report", R"({"reports":[{"type":"telemetry","machine":"00000000000000d1","platform":"macos-arm64","agent":"1.2.0","label":"Den","facts":{}}]})").status, 200);
        UPDRAFT_COMPARE(world.call("POST", "/v1/report", R"({"reports":[{"type":"machine_wake","machine":"00000000000000d1","network":"home","macs":["a4:83:e7:01:02:04"],"send":false}]})").status, 200);
        UPDRAFT_COMPARE(world.call("POST", "/v1/report", R"({"reports":[{"type":"machine_wake","machine":")" + kRoomy.toStdString() + R"(","network":"home","macs":[],"send":true}]})").status, 200);
        world.lastSeenDaysAgo(den, 30);
        world.client.refresh();
        UPDRAFT_TRY(world.client.machines().size() == 4, 10000);
        asked.clear();
        const auto before = world.client.commands().size();
        world.w->core()->askHowToWake({kSilent, den});
        UPDRAFT_TRY(world.client.commands().size() == before + 2, 10000);
        UPDRAFT_COMPARE(asked.size(), 1);
        REQUIRE((asked[0].contains("Wake Lobby through Build Mac.") && asked[0].contains("Wake Den through")));
    }

    void severalMachinesGetTagsAddedAndRemoved()
    {
        const QJsonArray two{QJsonObject{{"id", kLow}, {"tags", QJsonArray{"lab", "vip"}}}, QJsonObject{{"id", kRoomy}, {"tags", QJsonArray{"lab"}}}};
        MachineAboutDialog dlg(two, {"lab", "vip", "zoo"});
        dlg.accept();
        REQUIRE(!dlg.problem()->text().isEmpty());   // nothing chosen
        dlg.tags()->setText("Ümlaut");
        dlg.accept();
        UPDRAFT_COMPARE(dlg.result(), int(QDialog::Rejected));
        dlg.tags()->setText("zoo");
        dlg.removed()->setText("lab");
        dlg.accept();
        UPDRAFT_COMPARE(dlg.result(), int(QDialog::Accepted));
        UPDRAFT_COMPARE(dlg.path(), QString("/admin/tags"));
        const QJsonObject b = dlg.body();
        UPDRAFT_COMPARE(b.value(u"machines").toArray().size(), qsizetype(2));
        UPDRAFT_COMPARE(b.value(u"add").toArray(), (QJsonArray{"zoo"}));
        UPDRAFT_COMPARE(b.value(u"remove").toArray(), (QJsonArray{"lab"}));
        snapBoth(&dlg, "care-5-tags-several");
    }
};

UPDRAFT_CASE(TstFleetCareUi, tagsAndNotesAreShownFilteredAndEdited)
UPDRAFT_CASE(TstFleetCareUi, aFailingMachineIsExceptedForAWhile)
UPDRAFT_CASE(TstFleetCareUi, aPushGoesToTheChosenOrToAllThatFail)
UPDRAFT_CASE(TstFleetCareUi, complianceIsDrawnByDay)
UPDRAFT_CASE(TstFleetCareUi, aMachineThatIsGoneIsForgotten)
UPDRAFT_CASE(TstFleetCareUi, theMachinesShownAreExported)
UPDRAFT_CASE(TstFleetCareUi, aSleepingMachineIsWokenThroughAnother)
UPDRAFT_CASE(TstFleetCareUi, severalMachinesGetTagsAddedAndRemoved)
UPDRAFT_CASE(TstFleetCareUi, aConditionNarrowsTheMachines)
UPDRAFT_CASE(TstFleetCareUi, aServerThatIgnoresTheConditionIsNotBelieved)
