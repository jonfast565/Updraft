#include "Rig.h"

#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../support/GuiTestNetwork.h"
#include "../support/SessionConsole.h"
#include "Borrowed.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/agent/AgentService.h"
#include "updraft/agent/ServiceIo.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/desk/UnsupportedDesktop.h"
#include "updraft/session_ui/DeskItem.h"
#include "updraft/ui/DeskController.h"
#include "updraft/ui/TrayController.h"

#include <QTimer>
#ifndef _WIN32
#include <csignal>
#endif

using namespace updraft;

Rig::Rig(const std::string& desktopSettings, bool relay, bool system, bool vouched, bool ready)
{
    prepared = ready;

    for (const auto& category : ui::TrayController::notificationCategories())
    {
        notifier.addCategory(category);
    }

    me.saveKey();

    FleetServer::Options options;

    if (relay)
    {
        options.desk.port = 0;
    }

    me.serve(dir.filePath("updates"), &options);
    server = std::make_unique<FleetServer>(options);

    std::string err;

    REQUIRE_MESSAGE(server->start(&err), err);
    test::TestMachines::of(*server);
    test::TestAdmin::of(*server);

    const std::string url = "http://127.0.0.1:" + std::to_string(server->port());

    const std::string config = R"({"scope":"user","policy_repo":"a/b","github_api":")" + url +
                               R"(","machine_id":"m1","platform":"macos-arm64","root_certificate":")" + me.rootText() +
                               R"(","state_dir":")" + dir.filePath("state") + R"(","ipc_name":")" + dir.filePath("a") +
                               R"(","report":{"url":")" + url + R"(/v1/report","commands":true},"desktop":)" +
                               desktopSettings + "}";
    auto readConfig = agent::AgentConfig::fromJson(config, &err);

    REQUIRE_MESSAGE(readConfig, err);
    readConfig->startupDelayMs = 1000000;
    test::TestMachines::letIn(*server, readConfig->stateDir);
    readConfig->allowForeignTarget = true;
    net = std::make_unique<test::TestNetwork>(*readConfig);
    agent = std::make_unique<agent::AgentService>(*readConfig, agent::ServiceIo
    {
        net->reactor(),
        net->http(),
        {}
    });
    REQUIRE_MESSAGE(agent->start(&err), err);

    ui::DeskController::Options otherOptions;
    otherOptions.helloMs = 200;

    otherOptions.sound = [this]
    {
        return soundThere;
    };

    otherOptions.lookAgainMs = 100;

    otherOptions.serverLookup = [system](std::intptr_t h)
    {
        ipc::Peer peer = ipc::Peer::server(h);
        peer.sameUser = peer.sameUser || peer.admin; // what an administrator starts on Windows belongs to the group
        peer.admin = system;

        return peer;
    };

    if (system)
    {
        otherOptions.systemCheck = [](const std::string&, const ipc::Peer& p)
        {
            return p.admin;
        }; // as if it had the machine-wide name
    }

    otherOptions.desktop = [this]() -> std::unique_ptr<desk::Desktop>
    {
        desktop = &screen;

        if (!prepared)
        {
            return std::make_unique<desk::UnsupportedDesktop>("unsupported: no portal");
        }

        return std::make_unique<Borrowed>(screen);
    };

    tray = std::make_unique<ui::DeskController>(QStringList{ QString::fromStdString(dir.filePath("a")) }, &notifier,
                                                otherOptions);
    tray->start();

    c = std::make_unique<test::SessionConsole>(
        fleet::CommandAction::Desktop, url, QString::fromStdString(dir.filePath("console.ini")),
        QString::fromStdString(agent->engine().machineId()), QStringLiteral("Studio Mac"));
    c->open();

    const auto devicesHere = [this]
    {
        return soundHere;
    };

    desk()->setSoundDevices(devicesHere);

    // a report every now and then, as the agent's own timer would
    const auto onTimeout = [this]
    {
        agent->engine().checkNow();
    };

    QObject::connect(&poll, &QTimer::timeout, onTimeout);
    poll.start(300);
    UPDRAFT_TRY(desktop.load() != nullptr, 5000);

    if (vouched)
    {
        vouchAs("Studio Mac");
    }
    else
    {
        UPDRAFT_TRY(!key().empty(), 20000);
    }

    test::Wait::wait(500); // one hello with the desktop in it
}

void Rig::live(bool control)
{
    ask();
    consent(true);
    UPDRAFT_TRY(desk()->live() && pane()->hasPicture(), 10000);
    REQUIRE(!desk()->acts()); // it begins with looking

    if (control && desk()->whyNotControl().isEmpty())
    {
        take();
    }
}

void Rig::take() const
{
    REQUIRE_MESSAGE(c->click("control"), qPrintable(desk()->whyNotControl()));
    UPDRAFT_TRY(desk()->acts(), 5000);
    UPDRAFT_TRY(item()->hasActiveFocus(), 3000);
}

std::string Rig::history() const
{
    std::string all;

    const base::Json events = agent->engine().history(1000);
    for (const base::Json& e : events.array())
    {
        all += e["message"].asString() + "\n";
    }

    return all;
}
