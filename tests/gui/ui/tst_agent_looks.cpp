// How the agent's window looks with made-up facts: an agent that answers, and nothing else.
#include "../support/QuickLook.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ipc/Server.h"
#include "updraft/ui/AgentWindow.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui/WorkWords.h"

#include <QDir>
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

    // UPDRAFT_FRAMES=<dir>: an install from the click to its end, as numbered pictures at 20 a second (for a film).
    void film()
    {
        const QString dir = qEnvironmentVariable("UPDRAFT_FRAMES");
        if (dir.isEmpty()) return;
        QDir().mkpath(dir);
        Agent service;
        std::string &status = service.answers["status"];
        const auto become = [&status](const std::string &from, const std::string &to) { status.replace(status.find(from), from.size(), to); };
        become("working", "idle");
        service.answers["work"] = R"({"work":[]})";
        QSettings settings(m_dir.filePath("f.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({service.name()});
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());
        win.show();
        agent.start();
        UPDRAFT_TRY(win.desk()->updates()->rowCount() == 4, 5000);
        quick_style::Theme::instance()->force(false);
        int frame = 0;
        const auto shoot = [&](int frames) {
            for (int i = 0; i < frames; ++i) {
                updraft::test::Wait::wait(50);
                win.window()->grabWindow().save(dir + QStringLiteral("/%1.png").arg(frame++, 4, 10, QLatin1Char('0')));
            }
        };
        const auto step = [&](double done, int op) {
            base::Json p = *base::Json::parse(R"({"job":8,"product":"Acme App","kind":"update","version":"2.0.0","phase":"install","opCount":5,"elapsed":3})");
            service.server().broadcast("jobProgress", p.set("progress", done).set("opIndex", op).set("remaining", 12.0 * (1 - done)).set("detail", "Step " + std::to_string(op + 1)));
        };
        shoot(24);
        become("idle", "working");
        service.answers["work"] = R"({"work":[{"job":8,"kind":"install","action":"update","product":"Acme App","version":"2.0.0","state":"running","phase":"install","can":["stop","pause"]}]})";
        for (int i = 0; i <= 50; ++i) { step(i / 50.0, std::min(4, i / 10)); shoot(2); }
        become("working", "idle");
        std::string &products = service.answers["listProducts"];
        products = R"({"products":[{"name":"Acme App","installed":"2.0.0","previous":"1.0.0","channel":"stable","action":"none","target":"2.0.0","repairable":true},
            {"name":"Print Agent","installed":"3.4.1","channel":"stable","action":"none","target":"3.4.1"},{"name":"Field Notes","installed":"5.0.2","channel":"stable","action":"none","target":"5.0.2"}]})";
        service.answers["work"] = R"({"work":[]})";
        service.server().broadcast("jobFinished", *base::Json::parse(R"({"job":8,"product":"Acme App","version":"2.0.0","kind":"update","state":"succeeded","ok":true})"));
        shoot(24);
        quick_style::Theme::instance()->force(true);
        shoot(24);
    }

private:
    QTemporaryDir m_dir;
};

UPDRAFT_CASE(TstAgentLooks, updates)
UPDRAFT_CASE(TstAgentLooks, film)
