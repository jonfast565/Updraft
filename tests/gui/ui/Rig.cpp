#include "Rig.h"

#include "../support/GuiTestNetwork.h"
#include "support/RootText.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/agent/AgentService.h"
#include "updraft/agent/ServiceIo.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/ui/MessageController.h"
#include "updraft/ui/TrayController.h"

#include <QApplication>

using namespace updraft;

Rig::Rig()
{
    std::string err;

    config = agent::AgentConfig::fromJson(
        R"({"scope":"user","policy_repo":"a/b","github_api":"http://127.0.0.1:1","machine_id":"m1","platform":"macos-arm64","root_certificate":")" UPDRAFT_TEST_ROOT
        R"(","state_dir":")" +
            dir.filePath("state") + R"(","ipc_name":")" + dir.filePath("a") + R"("})",
        &err);
    REQUIRE_MESSAGE(config, err);
    config->startupDelayMs = 1000000;
    config->allowForeignTarget = true;
    net = std::make_unique<test::TestNetwork>(*config);
    service = std::make_unique<agent::AgentService>(*config, agent::ServiceIo
    {
        net->reactor(),
        net->http(),
        {}
    });
    REQUIRE_MESSAGE(service->start(&err), err);
    settings = std::make_unique<QSettings>(QString::fromStdString(dir.filePath("tray.ini")), QSettings::IniFormat);
    notifier = std::make_unique<notify::Notifier>(&sink, settings.get());

    for (const auto& cat : ui::TrayController::notificationCategories())
    {
        notifier->addCategory(cat);
    }

    messages = std::make_unique<ui::MessageController>(QStringList{ QString::fromStdString(dir.filePath("a")) },
                                                       notifier.get(), nullptr, 200);
    messages->start();
    test::Wait::wait(300);
}
