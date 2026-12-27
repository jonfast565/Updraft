// A planned restart as the person at the machine sees it: a real agent with a made-up restart, its socket, the
// notification, the menu item and the window. Nothing here can restart the machine.
// UPDRAFT_SCREENSHOTS=<dir> saves the window in light and dark mode.
#include "RootText.h"
#include "../support/GuiTestNetwork.h"
#include "../support/QuickLook.h"

#include "updraft/agent/AgentService.h"
#include "updraft/ui/RestartController.h"
#include "updraft/ui/TrayController.h"

#include "Test.h"
#include "TestUtil.h"

#include <QApplication>

using namespace updraft;
using client::RestartPlan;
using updraft::test::QuickLook;

namespace
{

class Sink final : public notify::NotificationSink
{
public:
    void show(const notify::Notification& n) override { bodies << n.body; }

    QStringList bodies;
};

} // namespace

class TstRestartUi
{
public:
    void warnedAndPutOff()
    {
        test::TempDir dir;
        std::string err;
        auto c = agent::AgentConfig::fromJson(
            R"({"scope":"user","policy_repo":"a/b","github_api":"http://127.0.0.1:1","machine_id":"m1","platform":"macos-arm64","root_certificate":")" UPDRAFT_TEST_ROOT
            R"(","state_dir":")" +
                dir.filePath("state") + R"(","ipc_name":")" + dir.filePath("a") +
                R"(","restart":{"enabled":true,"defer_hours":3}})",
            &err);
        REQUIRE_MESSAGE(c, err);
        c->startupDelayMs = 1000000;
        c->allowForeignTarget = true;
        test::TestNetwork net(*c);
        agent::AgentService service(*c, agent::ServiceIo
        {
            net.reactor(),
            net.http(),
            {}
        });
        service.engine().setRestarter(
        {
            []
            {
                return std::string("not in a test");
            },
            []
            {
                return agent::BootMark{ "b", 1 };
            },
            true
        });
        REQUIRE_MESSAGE(service.start(&err), err);

        QSettings settings(QString::fromStdString(dir.filePath("tray.ini")), QSettings::IniFormat);
        Sink sink;
        notify::Notifier notifier(&sink, &settings);

        for (const auto& cat : ui::TrayController::notificationCategories())
        {
            notifier.addCategory(cat);
        }

        ui::RestartController restarts({ QString::fromStdString(dir.filePath("a")) }, &notifier, nullptr, 200);
        restarts.start();
        test::Wait::wait(300);
        REQUIRE(!restarts.menuAction()->isVisible());
        REQUIRE(!restarts.notice());

        fleet::Command cmd;
        cmd.id = "cmd-1";
        cmd.action = fleet::CommandAction::Restart;
        UPDRAFT_COMPARE(service.engine().startRestart(cmd), std::string());
        UPDRAFT_TRY(restarts.notice() != nullptr, 5000); // any time is allowed, so the last warning comes at once
        ui::RestartNotice* n = restarts.notice();
        REQUIRE(n->headline().startsWith("This computer restarts "));
        REQUIRE(n->details().contains("Save your work."));
        REQUIRE((n->canHour() && n->canLatest()));
        REQUIRE(restarts.menuAction()->isVisible());
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(n->window()), QString());

        for (const char* b : { "hour", "latest", "close" })
        { // no text cut off
            const QQuickItem* i = QuickLook::item(n->window(), b);
            REQUIRE(i);
            REQUIRE(i->width() >= i->implicitWidth());
        }

        QuickLook::snapBoth(n->window(), "restart-1-warning");

        REQUIRE(QuickLook::click(n->window(), "hour"));
        UPDRAFT_TRY(restarts.notice() == nullptr, 5000);
        UPDRAFT_COMPARE(service.engine().status()["restart"]["phase"].asString(), std::string("planned"));
        UPDRAFT_TRY(sink.bodies.size() == 1, 5000); // told once when it is now
        test::Wait::wait(700);
        UPDRAFT_COMPARE(sink.bodies.size(), 1);
        restarts.menuAction()->trigger();
        REQUIRE(restarts.notice() != nullptr);
        test::Wait::wait(50);
        REQUIRE(QuickLook::click(restarts.notice()->window(), "latest"));
        UPDRAFT_TRY(!service.engine().status()["restart"]["postpone"].asBool(true), 5000);
        UPDRAFT_TRY(restarts.notice() == nullptr, 5000);
        restarts.menuAction()->trigger();
        REQUIRE(!QuickLook::item(restarts.notice()->window(), "latest"));
        REQUIRE(restarts.notice()->details().contains("can't be put off"));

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
        REQUIRE(n.details().contains("<b>Alex</b>"));  // as text
        REQUIRE(!QuickLook::item(n.window(), "hour")); // an hour is past the limit
        REQUIRE(QuickLook::item(n.window(), "latest"));
        p.postpone = false;
        n.setPlan(p);
        QuickLook::snapBoth(n.window(), "restart-2-final");
        p.phase = RestartPlan::Phase::Restarting;
        n.setPlan(p);
        REQUIRE(n.headline().contains("is restarting"));

        REQUIRE(!RestartPlan::read({}));
        REQUIRE(!RestartPlan::read(base::Json().set("at", "soon")));
        REQUIRE(!RestartPlan::read(base::Json("text")));
    }
};

UPDRAFT_CASE(TstRestartUi, warnedAndPutOff)
UPDRAFT_CASE(TstRestartUi, whatTheWindowSays)
