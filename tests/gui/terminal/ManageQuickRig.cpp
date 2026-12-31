#include "ManageQuickRig.h"

#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../../manage/FakeMachine.h"
#include "../../manage/Rig.h"
#include "../support/GuiTestNetwork.h"
#include "../support/SessionConsole.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "updraft/agent/AgentService.h"
#include "updraft/agent/ServiceIo.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/desk_net/RelayLink.h"

#include <QGuiApplication>
#include <QSignalSpy>
#include <QTime>
#include <QTimer>

using namespace updraft;

ManageQuickRig::ManageQuickRig(bool allowed, bool control)
{
    me.saveKey();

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
    config.set("manage", base::Json().set("enabled", allowed).set("control", control));

    auto readConfig = agent::AgentConfig::fromJson(config.dump(), &err);

    REQUIRE_MESSAGE(readConfig, err);
    readConfig->startupDelayMs = 1000000;
    test::TestMachines::letIn(*server, readConfig->stateDir);
    readConfig->allowForeignTarget = true;
    fill();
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

    const auto makeMachine = [this](manage::Machine::Stopped s)
    {
        return std::make_unique<managetest::FakeMachine>(world, std::move(s));
    };

    agent = std::make_unique<agent::AgentService>(
        *readConfig, agent::ServiceIo
        {
            net->reactor(),
            net->http(),
            {},
            makeLine,
            makeMachine
        });
    REQUIRE_MESSAGE(agent->start(&err), err);
    c = std::make_unique<test::SessionConsole>(
        fleet::CommandAction::Manage, url, QString::fromStdString(dir.filePath("console.ini")),
        QString::fromStdString(agent->engine().machineId()), QStringLiteral("build-04"));

    const auto onTimeout = [this]
    {
        agent->engine().checkNow();
    };

    QObject::connect(&poll, &QTimer::timeout, onTimeout);
    poll.start(300);
    test::Vouching::by(me.fleet, me.who, *server, agent->engine().machineId(), "build-04");
    c->open();
}

void ManageQuickRig::fill()
{
    using manage::AtStart;

    world.services =
    {
        {
            "cron.service",
            "Regular background program processing daemon",
            manage::ServiceState::Running,
            AtStart::On,
            71,
            ""
        },
        {
            "nginx.service",
            "A high performance web server and a reverse proxy server",
            manage::ServiceState::Failed,
            AtStart::On,
            0,
            ""
        },
        {
            "postgresql@17-main.service",
            "PostgreSQL Cluster 17-main",
            manage::ServiceState::Running,
            AtStart::On,
            412,
            ""
        },
        {
            "rsync.service",
            "fast remote file copy program daemon",
            manage::ServiceState::Stopped,
            AtStart::Off,
            0,
            ""
        },
        {
            "ssh.service",
            "OpenBSD Secure Shell server",
            manage::ServiceState::Running,
            AtStart::On,
            89,
            ""
        },
        {
            "systemd-journald.service",
            "Journal Service",
            manage::ServiceState::Running,
            AtStart::Fixed,
            33,
            "system-service"
        },
        {
            "updraftd.service",
            "Updraft update agent",
            manage::ServiceState::Running,
            AtStart::On,
            95,
            "own-service"
        }
    };

    world.processes =
    {
        {
            1,
            0,
            7,
            900,
            13 << 20,
            "root",
            "systemd",
            "/sbin/init",
            "system-process"
        },
        {
            42,
            1,
            1000,
            500,
            88 << 20,
            "anna",
            "worker",
            "worker --jobs 4",
            ""
        },
        {
            412,
            1,
            1100,
            9000,
            231 << 20,
            "postgres",
            "postgres",
            "/usr/lib/postgresql/17/bin/postgres -D /var/lib/postgresql/17/main",
            ""
        }
    };

    const std::int64_t now = QDateTime(QDate(2026, 12, 25), QTime(14, 3, 20)).toMSecsSinceEpoch();
    world.past =
    {
        {
            now - 90000,
            manage::LogLevel::Info,
            "sshd",
            "Accepted publickey for anna from 10.0.0.7 port 51422"
        },
        {
            now - 60000,
            manage::LogLevel::Error,
            "nginx",
            "bind() to 0.0.0.0:80 failed (98: Address already in use)"
        },
        {
            now - 59000,
            manage::LogLevel::Error,
            "nginx",
            "still could not bind()"
        },
        {
            now - 30000,
            manage::LogLevel::Warning,
            "postgres",
            "checkpoints are occurring too frequently (9 seconds apart)"
        }
    };
}

void ManageQuickRig::start(bool control) const
{
    if (control)
    {
        REQUIRE(c->click("scope1"));
    }

    REQUIRE_MESSAGE(c->click("start"), qPrintable(desk()->whyNot()));
    UPDRAFT_TRY(desk()->live() || !c->problem().isEmpty(), 15000);
    REQUIRE_MESSAGE(desk()->live(), qPrintable(c->problem()));
}

std::string ManageQuickRig::history() const
{
    std::string all;

    const base::Json events = agent->engine().history(1000);
    for (const base::Json& e : events.array())
    {
        all += e["message"].asString() + "\n";
    }

    return all;
}

QStringList ManageQuickRig::column(const fleet_ui::RowsModel* rows, int at)
{
    QStringList out;

    for (int i = 0; i < rows->count(); ++i)
    {
        out << rows->rows()[i]["cells"].toStringList().value(at);
    }

    return out;
}
