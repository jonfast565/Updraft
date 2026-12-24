// A planned restart as the person at the machine sees it: a real agent with a made-up restart, its socket, the
// notification, the menu item and the window. Nothing here can restart the machine.
// UPDRAFT_SCREENSHOTS=<dir> saves the window in light and dark mode.
#include "RootText.h"
#include "../support/GuiTestNetwork.h"
#include "../support/Snap.h"

#include "updraft/agent/AgentService.h"
#include "updraft/ui/RestartController.h"
#include "updraft/ui/TrayController.h"

#include "Test.h"
#include "TestUtil.h"

#include <QAbstractButton>
#include <QApplication>

using namespace updraft;
using client::RestartPlan;

namespace {

class Sink final : public notify::NotificationSink {
public:
    void show(const notify::Notification &n) override { bodies << n.body; }
    QStringList bodies;
};

QPalette darkPalette()
{
    QPalette p;
    for (const auto &[role, c] : std::initializer_list<std::pair<QPalette::ColorRole, QColor>>{
             {QPalette::Window, {0x1e, 0x1e, 0x1e}}, {QPalette::WindowText, {0xef, 0xef, 0xef}}, {QPalette::Base, {0x19, 0x19, 0x19}},
             {QPalette::Text, {0xef, 0xef, 0xef}}, {QPalette::Button, {0x2a, 0x2a, 0x2a}}, {QPalette::ButtonText, {0xef, 0xef, 0xef}},
             {QPalette::AlternateBase, {0x24, 0x24, 0x24}}, {QPalette::Highlight, {0x33, 0x8c, 0xed}}})
        p.setColor(role, c);
    return p;
}

void snapBoth(QWidget *w, const QString &name)
{
    const QPalette before = qApp->palette();
    test::Wait::wait(60);
    test::snap(w, name, false);
    qApp->setPalette(darkPalette());
    test::Wait::wait(60);
    test::snap(w, name + "-dark", false);
    qApp->setPalette(before);
    test::Wait::wait(60);
}

} // namespace

class TstRestartUi {
public:
    void warnedAndPutOff()
    {
        test::TempDir dir;
        std::string err;
        auto c = agent::AgentConfig::fromJson(R"({"scope":"user","policy_repo":"a/b","github_api":"http://127.0.0.1:1","machine_id":"m1","platform":"macos-arm64","root_certificate":")" UPDRAFT_TEST_ROOT R"(","state_dir":")" +
                                                  dir.filePath("state") + R"(","ipc_name":")" + dir.filePath("a") + R"(","restart":{"enabled":true,"defer_hours":3}})", &err);
        REQUIRE_MESSAGE(c, err);
        c->startupDelayMs = 1000000;
        c->allowForeignTarget = true;
        test::TestNetwork net(*c);
        agent::AgentService service(*c, agent::ServiceIo{net.reactor(), net.http(), {}});
        service.engine().setRestarter({[] { return std::string("not in a test"); }, [] { return agent::BootMark{"b", 1}; }, true});
        REQUIRE_MESSAGE(service.start(&err), err);

        QSettings settings(QString::fromStdString(dir.filePath("tray.ini")), QSettings::IniFormat);
        Sink sink;
        notify::Notifier notifier(&sink, &settings);
        for (const auto &cat : ui::TrayController::notificationCategories()) notifier.addCategory(cat);
        ui::RestartController restarts({QString::fromStdString(dir.filePath("a"))}, &notifier, nullptr, 200);
        restarts.start();
        test::Wait::wait(300);
        REQUIRE(!restarts.menuAction()->isVisible());
        REQUIRE(!restarts.notice());

        fleet::Command cmd;
        cmd.id = "cmd-1";
        cmd.action = fleet::CommandAction::Restart;
        UPDRAFT_COMPARE(service.engine().startRestart(cmd), std::string());
        UPDRAFT_TRY(restarts.notice() != nullptr, 5000);   // any time is allowed, so the last warning comes at once
        ui::RestartNotice *n = restarts.notice();
        REQUIRE(n->headline()->text().startsWith("This computer restarts "));
        REQUIRE(n->details()->text().contains("Save your work."));
        REQUIRE((n->hourButton()->isVisibleTo(n) && n->latestButton()->isVisibleTo(n)));
        REQUIRE(restarts.menuAction()->isVisible());
        for (const QAbstractButton *b : n->findChildren<QAbstractButton *>()) REQUIRE(!b->accessibleName().isEmpty());
        for (const QPushButton *b : {n->hourButton(), n->latestButton(), n->closeButton()}) REQUIRE(b->width() >= b->sizeHint().width());   // no text cut off
        snapBoth(n, "restart-1-warning");

        n->hourButton()->click();
        UPDRAFT_TRY(restarts.notice() == nullptr, 5000);
        UPDRAFT_COMPARE(service.engine().status()["restart"]["phase"].asString(), std::string("planned"));
        UPDRAFT_TRY(sink.bodies.size() == 1, 5000);        // told once when it is now
        test::Wait::wait(700);
        UPDRAFT_COMPARE(sink.bodies.size(), 1);
        restarts.menuAction()->trigger();
        REQUIRE(restarts.notice() != nullptr);
        restarts.notice()->latestButton()->click();
        UPDRAFT_TRY(!service.engine().status()["restart"]["postpone"].asBool(true), 5000);
        UPDRAFT_TRY(restarts.notice() == nullptr, 5000);
        restarts.menuAction()->trigger();
        REQUIRE(!restarts.notice()->latestButton()->isVisibleTo(restarts.notice()));
        REQUIRE(restarts.notice()->details()->text().contains("can't be put off"));

        REQUIRE(service.engine().restarts()->cancel("cmd-1"));
        UPDRAFT_TRY(!restarts.menuAction()->isVisible(), 5000);
        REQUIRE(!restarts.notice());
    }

    void whatTheWindowSays()
    {
        RestartPlan p;
        p.by = "<b>Alex</b>";
        p.at = base::Time::now() + std::chrono::seconds(330);
        p.latest = p.at + std::chrono::minutes(20);
        p.phase = RestartPlan::Phase::Warning;
        p.postpone = true;
        ui::RestartNotice n(p);
        n.show();
        REQUIRE(n.details()->text().contains("<b>Alex</b>"));   // as text
        REQUIRE(!n.hourButton()->isVisibleTo(&n));              // an hour is past the limit
        REQUIRE(n.latestButton()->isVisibleTo(&n));
        p.postpone = false;
        n.setPlan(p);
        snapBoth(&n, "restart-2-final");
        p.phase = RestartPlan::Phase::Restarting;
        n.setPlan(p);
        REQUIRE(n.headline()->text().contains("is restarting"));

        REQUIRE(!RestartPlan::read({}));
        REQUIRE(!RestartPlan::read(base::Json().set("at", "soon")));
        REQUIRE(!RestartPlan::read(base::Json("text")));
    }
};

UPDRAFT_CASE(TstRestartUi, warnedAndPutOff)
UPDRAFT_CASE(TstRestartUi, whatTheWindowSays)
