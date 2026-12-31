#include "TerminalQuickRig.h"

#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../../terminal/Rig.h"
#include "../../terminal/Shells.h"
#include "../support/GuiTestNetwork.h"
#include "../support/SessionConsole.h"
#include "support/Fetch.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "updraft/agent/AgentService.h"
#include "updraft/agent/ServiceIo.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/session_ui/TerminalItem.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTimer>

using namespace updraft;

TerminalQuickRig::TerminalQuickRig(bool allowed, bool vouched, bool savedKey)
{
    if (savedKey)
    {
        me.saveKey();
    }
    else
    {
        test::SessionConsole::noSavedKey();
    }

    FleetServer::Options options;
    options.desk.on = true;

    me.serve(dir.filePath("updates"), &options);
    server = std::make_unique<FleetServer>(options);

    std::string err;

    REQUIRE_MESSAGE(server->start(&err), err);
    test::TestMachines::of(*server);
    test::TestAdmin::of(*server);

    const std::string url = "http://127.0.0.1:" + std::to_string(server->port());
    base::Json config;

    config.set("scope", "user")
        .set("policy_repo", "a/b")
        .set("github_api", "http://127.0.0.1:1")
        .set("machine_id", "m1")
        .set("platform", "macos-arm64");
    config.set("root_certificate", me.rootText())
        .set("state_dir", dir.filePath("state"))
        .set("ipc_name", dir.filePath("a"));
    config.set("report", base::Json().set("url", url + "/v1/report").set("commands", true));
    config.set("terminal", base::Json().set("enabled", allowed).set("shell", termtest::Shells::forAgent(home.path())));

    auto readConfig = agent::AgentConfig::fromJson(config.dump(), &err);

    REQUIRE_MESSAGE(readConfig, err);
    readConfig->startupDelayMs = 1000000;
    test::TestMachines::letIn(*server, readConfig->stateDir);
    readConfig->allowForeignTarget = true;
    net = std::make_unique<test::TestNetwork>(*readConfig);

    const auto makeLine = [](const std::string& relay, const std::string& session, const std::string& ticket)
    {
        using desk_net::RelayLink;

        return std::make_unique<RelayLink>(RelayLink::Options
        {
            relay,
            session,
            RelayLink::Role::Agent,
            ticket,
            {}
        });
    };

    agent = std::make_unique<agent::AgentService>(*readConfig,
                                                  agent::ServiceIo
                                                  {
                                                      net->reactor(),
                                                      net->http(),
                                                      {},
                                                      makeLine
                                                  });
    REQUIRE_MESSAGE(agent->start(&err), err);
    c = std::make_unique<test::SessionConsole>(
        fleet::CommandAction::Terminal, url, QString::fromStdString(dir.filePath("console.ini")),
        QString::fromStdString(agent->engine().machineId()), QStringLiteral("build-04"));

    const auto onTimeout = [this]
    {
        agent->engine().checkNow();
    };

    QObject::connect(&poll, &QTimer::timeout, onTimeout);
    poll.start(300);

    if (vouched)
    {
        test::Vouching::by(me.fleet, me.who, *server, agent->engine().machineId(), "build-04");
    }
    else
    {
        UPDRAFT_TRY(!key().empty(), 20000);
    }

    c->open();
}

std::string TerminalQuickRig::history() const
{
    std::string all;

    const base::Json events = agent->engine().history(1000);
    for (const base::Json& e : events.array())
    {
        all += e["message"].asString() + "\n";
    }

    return all;
}
