// How the agent's window looks with made-up facts: an agent that answers, and nothing else.
#include "../support/QuickLook.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ipc/Server.h"
#include "updraft/ui/AgentWindow.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui/WorkWords.h"

#include <QSettings>
#include <QTemporaryDir>

using namespace updraft;
using updraft::test::QuickLook;

class TstAgentLooks : public QObject {
public:
    // An agent that answers with what it was given.
    class Agent {
    public:
        Agent() : m_name("updraft-looks-" + std::to_string(QCoreApplication::applicationPid())),
                  m_server(m_reactor, [this](const std::string &m, const base::Json &) { return ipc::Reply::ok(answers.count(m) ? *base::Json::parse(answers[m]) : base::Json()); })
        {
            std::string err;
            REQUIRE_MESSAGE(m_server.listen(m_name, false, &err), err);
        }
        QString name() const { return QString::fromStdString(m_name); }
        ipc::Server &server() { return m_server; }
        std::map<std::string, std::string> answers{
            {"status", R"({"state":"working","lastCheck":"2026-12-23T10:00:00Z","maintenanceWindow":true,"machineId":"3f9c2a7be1d04c55","platform":"macos-arm64","policySerial":42})"},
            {"listProducts", R"j({"products":[
                {"name":"Print Agent","installed":"3.4.1","previous":"3.4.0","channel":"stable","action":"none","target":"3.4.1","repairable":true},
                {"name":"Acme App","installed":"1.0.0","channel":"stable","action":"upgrade","target":"2.0.0","repairable":true,"pending":{"version":"2.0.0","from":"1.0.0","reason":"approval",
                 "notes":"### Offline mode\nKeep working without a network. Your changes are sent when you are back.\n\n### Also new\n- Sync is **twice as fast**\n- Fixed a crash when a project name had an emoji\n\n![pixel](https://example.com/p.png)\n\n[Full changelog](https://example.com/changes)"}},
                {"name":"Beta Tools","installed":"1.1.0","channel":"beta","action":"upgrade","target":"1.2.0"},
                {"name":"Field Notes","installed":"5.0.2","channel":"stable","action":"none","target":"5.0.2"}]})j"},
            {"work", R"({"work":[{"job":7,"kind":"install","action":"update","product":"Beta Tools","version":"1.2.0","state":"running","phase":"install","can":["stop","pause"]}]})"}};

    private:
        std::string m_name;
        io::QtReactor m_reactor;
        ipc::Server m_server;
    };

    void updates()
    {
        Agent service;
        QSettings settings(m_dir.filePath("s.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({service.name()});
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());
        win.show();
        QuickLook::snapBoth(win.window(), "0-not-running");
        agent.start();
        UPDRAFT_TRY(win.desk()->updates()->rowCount() == 4, 5000);
        service.server().broadcast("jobProgress", *base::Json::parse(R"({"job":7,"product":"Beta Tools","kind":"update","version":"1.2.0","phase":"install","progress":0.4,"opIndex":1,"opCount":5,"remaining":41,"elapsed":20,"detail":"Copying files"})"));
        UPDRAFT_TRY(!agent.progress().isEmpty(), 5000);
        win.desk()->updates()->select(ui::UpdatesModel::productKey("Acme App"));
        UPDRAFT_COMPARE(QuickLook::unnamed(win.window()), QString());
        QuickLook::snapBoth(win.window(), "1-ready");
        win.desk()->updates()->select(ui::UpdatesModel::productKey("Beta Tools"));
        QuickLook::snapBoth(win.window(), "2-installing");
        win.desk()->updates()->select(ui::UpdatesModel::productKey("Print Agent"));
        QuickLook::snapBoth(win.window(), "3-up-to-date");
    }

private:
    QTemporaryDir m_dir;
};

UPDRAFT_CASE(TstAgentLooks, updates)
