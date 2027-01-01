#include "DiskQuickRig.h"

#include "support/TestMachines.h"
#include "support/TestUtil.h"
#include "updraft/agent/ServiceIo.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Fs.h"
#include "updraft/desk_net/RelayLink.h"

#ifdef _WIN32
#include <windows.h>
#endif

DiskQuickRig::DiskQuickRig(bool change, bool limited)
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

    base::Json files = base::Json().set("enabled", true).set("change", change);

    if (limited)
    {
        files.set("folders", base::Json().push(there()));
    }

    config.set("files", files);

    auto readConfig = agent::AgentConfig::fromJson(config.dump(), &err);

    REQUIRE_MESSAGE(readConfig, err);
    readConfig->startupDelayMs = 1000000;
    test::TestMachines::letIn(*server, readConfig->stateDir);
    readConfig->allowForeignTarget = true;
    net = std::make_unique<test::TestNetwork>(*readConfig);

    fill(there("report.pdf"), std::string(300'000, 'r'));
    fill(there("notes.txt"), "remember the milk");
    fill(there(kMarked), "no markup");
    fill(there(".profile"), "hidden");
#ifdef _WIN32
    REQUIRE(SetFileAttributesA(there(".profile").c_str(), FILE_ATTRIBUTE_HIDDEN)); // a dot hides nothing there
#endif
    fill(there("logs/one.log"), "1");
    fill(there("logs/two.log"), "22");
    fill(here("letter.txt"), "dear machine");
    REQUIRE(base::Fs::makeDirs(there("archive")));
    REQUIRE(base::Fs::makeDirs(here("got")));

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
                                                      makeLine,
                                                      {}
                                                  });
    REQUIRE_MESSAGE(agent->start(&err), err);
    c = std::make_unique<test::SessionConsole>(
        fleet::CommandAction::Files, url, QString::fromStdString(dir.filePath("console.ini")),
        QString::fromStdString(agent->engine().machineId()), QStringLiteral("build-04"));

    const auto onTimeout = [this]
    {
        agent->engine().checkNow();
    };

    QObject::connect(&poll, &QTimer::timeout, onTimeout);
    poll.start(300);
    test::Vouching::by(me.fleet, me.who, *server, agent->engine().machineId(), "build-04");
    c->open();

    fleet_ui::DiskDesk::Choose choose;

    choose.files = [this]
    {
        return toSend;
    };

    choose.folder = [this](const QString&)
    {
        return getTo;
    };

    desk()->setChoose(std::move(choose));
}

std::string DiskQuickRig::there(const std::string& path) const
{
    return dir.filePath("there") + (path.empty() ? "" : "/" + path);
}

std::string DiskQuickRig::here(const std::string& path) const
{
    return dir.filePath("here") + (path.empty() ? "" : "/" + path);
}

void DiskQuickRig::fill(const std::string& path, const std::string& text)
{
    REQUIRE(base::Fs::makeDirs(path.substr(0, path.rfind('/'))));
    REQUIRE(test::writeFile(path, text));
}

void DiskQuickRig::start(bool change) const
{
    if (change)
    {
        REQUIRE(c->click("scope1"));
    }

    REQUIRE_MESSAGE(c->click("start"), qPrintable(desk()->whyNot()));
    UPDRAFT_TRY(desk()->live() || !c->problem().isEmpty(), 15000);
    REQUIRE_MESSAGE(desk()->live(), qPrintable(c->problem()));
    UPDRAFT_TRY(desk()->folder()->state() == fleet_ui::DiskFolder::Filled, 5000);
}

void DiskQuickRig::look(const std::string& folder) const
{
    desk()->go(QString::fromStdString(there(folder)));
    UPDRAFT_TRY(desk()->folder()->state() != fleet_ui::DiskFolder::Loading, 5000);
}

QString DiskQuickRig::names() const
{
    QStringList out;

    const fleet_ui::DiskFolder* folder = desk()->folder();
    for (int i = 0; i < folder->rowCount(); ++i)
    {
        out << folder->data(folder->index(i), Qt::UserRole).toString();
    }

    return out.join(u", ");
}

std::string DiskQuickRig::history() const
{
    std::string all;

    const base::Json events = agent->engine().history(1000);
    for (const base::Json& e : events.array())
    {
        all += e["message"].asString() + "\n";
    }

    return all;
}
