// A planned restart as the person at the machine sees it: a real agent with a made-up restart, its socket, the
// notification, the menu item and the window. Nothing here can restart the machine.
// UPDRAFT_SCREENSHOTS=<dir> saves the window in light and dark mode.
#include "../support/GuiTestNetwork.h"
#include "../support/QuickLook.h"
#include "RestartUiSink.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/agent/AgentService.h"
#include "updraft/agent/RestartKeeper.h"
#include "updraft/agent/ServiceIo.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/ui/RestartController.h"
#include "updraft/ui/TrayController.h"

#include <QApplication>

using namespace updraft;
using client::RestartPlan;
using updraft::test::QuickLook;

class TstRestartUi
{
public:
    void warnedAndPutOff()
    {
        test::TempDir dir;
        std::string err;
        auto config = agent::AgentConfig::fromJson(
            R"({"scope":"user","policy_repo":"a/b","github_api":"http://127.0.0.1:1","machine_id":"m1","platform":"macos-arm64","root_certificate":")" UPDRAFT_TEST_ROOT
            R"(","state_dir":")" +
                dir.filePath("state") + R"(","ipc_name":")" + dir.filePath("a") +
                R"(","restart":{"enabled":true,"defer_hours":3}})",
            &err);

        REQUIRE_MESSAGE(config, err);
        config->startupDelayMs = 1000000;
        config->allowForeignTarget = true;

        test::TestNetwork net(*config);
        agent::AgentService service(*config, agent::ServiceIo
        {
            net.reactor(),
            net.http(),
            {}
        });

        const auto refuseRestart = []
        {
            return std::string("not in a test");
        };

        const auto firstBoot = []
        {
            return updraft::BootMark{ "b", 1 };
        };

        service.engine().machine().restarter = { refuseRestart, firstBoot, true };
        REQUIRE_MESSAGE(service.start(&err), err);

        QSettings settings(QString::fromStdString(dir.filePath("tray.ini")), QSettings::IniFormat);
        RestartUiSink sink;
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

        UPDRAFT_COMPARE(service.engine().commands().run({ cmd }).code, std::string("queued"));
        UPDRAFT_TRY(restarts.notice() != nullptr, 5000); // any time is allowed, so the last warning comes at once

        ui::RestartNotice* notice = restarts.notice();

        REQUIRE(notice->headline().startsWith("This computer restarts "));
        REQUIRE(notice->details().contains("Save your work."));
        REQUIRE((notice->canHour() && notice->canLatest()));
        REQUIRE(restarts.menuAction()->isVisible());
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(notice->window()), QString());

        for (const char* b : { "hour", "latest", "close" })
        {
            // no text cut off
            const QQuickItem* item = QuickLook::item(notice->window(), b);

            REQUIRE(item);
            REQUIRE(item->width() >= item->implicitWidth());
        }

        QuickLook::snapBoth(notice->window(), "restart-1-warning");

        REQUIRE(QuickLook::click(notice->window(), "hour"));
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
        RestartPlan plan;
        plan.by = "<b>Alex</b>";
        plan.at = base::Time::now() + std::chrono::seconds(330);
        plan.latest = plan.at + std::chrono::minutes(20);
        plan.phase = RestartPlan::Phase::Warning;
        plan.postpone = true;
        ui::RestartNotice notice(plan);

        notice.show();
        REQUIRE(notice.details().contains("<b>Alex</b>"));  // as text
        REQUIRE(!QuickLook::item(notice.window(), "hour")); // an hour is past the limit
        REQUIRE(QuickLook::item(notice.window(), "latest"));
        plan.postpone = false;
        notice.setPlan(plan);
        QuickLook::snapBoth(notice.window(), "restart-2-final");
        plan.phase = RestartPlan::Phase::Restarting;
        notice.setPlan(plan);
        REQUIRE(notice.headline().contains("is restarting"));

        REQUIRE(!RestartPlan::read({}));
        REQUIRE(!RestartPlan::read(base::Json().set("at", "soon")));
        REQUIRE(!RestartPlan::read(base::Json("text")));
    }
};

UPDRAFT_CASE(TstRestartUi, warnedAndPutOff)
UPDRAFT_CASE(TstRestartUi, whatTheWindowSays)
