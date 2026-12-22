// Looking after a fleet in the console (offscreen), against a real in-process fleet server.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../support/Snap.h"
#include "../support/FleetServerTest.h"
#include "FleetServer.h"
#include "Fetch.h"
#include "updraft/base/Json.h"
#include "updraft/fleet_ui/ConsoleWindow.h"

#include <QApplication>
#include <QCompleter>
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
    std::unique_ptr<FleetServer> server;
    QtFleetClient client;
    std::unique_ptr<ConsoleWindow> w;

    World()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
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
};

UPDRAFT_CASE(TstFleetCareUi, aConditionNarrowsTheMachines)
UPDRAFT_CASE(TstFleetCareUi, aServerThatIgnoresTheConditionIsNotBelieved)
