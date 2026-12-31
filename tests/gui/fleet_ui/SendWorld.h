// +--------------------------------------------------------------------------------------------------+
// | File:        SendWorld.h                                                                         |
// | Description: The console's sheet for sending commands, on a real server with a lab and a lobby   |
// |              machine.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../../libs/fleet_server/src/FleetServer.h"
#include "support/Fetch.h"
#include "support/Operator.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "support/ThisComputer.h"
#include "updraft/base/Crypto.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_ui/SendDesk.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

struct SendWorld
{
    static inline const QString kLab = "0123456789abcdef";
    static inline const QString kLobby = "fedcba9876543210";

    test::Operator alex
    {
        "Alex",
        { "message", "install", "restart", "packages", "check-now", "uninstall" }
    };
    test::Operator sam
    {
        "Sam",
        { "install" }
    };
    test::ThisComputer here; // knows no fleet yet
    test::TestFleet fleet;
    QTemporaryDir dir;
    FleetServer server
    {
        [this]
        {
            FleetServer::Options options;
            options.rootFile =
                file("root.pem", QByteArray::fromStdString(fleet.root.front().pem())).toStdString();
            options.updates.folder = dir.filePath("updates").toStdString();

            REQUIRE(QDir().mkpath(dir.filePath("updates")));
            file("updates/trust.json", QByteArray::fromStdString(fleet.json()));
            file("updates/trust.json.sig", QByteArray::fromStdString(fleet.sig()));
            test::ThisComputer::know(fleet);
            return options;
        }()
    };
    QtFleetClient client;
    ConsoleCore core{ &client };
    SendDesk desk{ &core };

    explicit SendWorld(int machines = 2, const std::vector<std::string>& needsTwo = {});

    QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.port()); }

    void post(const std::string& report) const
    {
        UPDRAFT_COMPARE(
            test::Fetch::run("POST", base().toStdString() + "/v1/report", "", R"({"reports":[)" + report + "]}").status,
            200);
    }

    void report(const QString& id, const std::string& platform, const QString& name, const std::string& version,
                const std::string& facts) const
    {
        const std::string who = R"("machine":")" + id.toStdString() + R"(","platform":")" + platform + "\"";

        post(R"({"type":"telemetry",)" + who + R"(,"agent":"1.2.0","label":")" + name.toStdString() +
             R"(","host_groups":["lab"],"facts":)" + facts + "}");
        post(R"({"type":"state",)" + who + R"(,"agent":"1.2.0","products":[{"product":"acme-app","installed":")" +
             version + R"(","channel":"stable"}]})");
    }

    QString file(const QString& name, const QByteArray& text) const
    {
        QFile currentFile(dir.filePath(name));

        REQUIRE(currentFile.open(QIODevice::WriteOnly));
        currentFile.write(text);
        return currentFile.fileName();
    }

    QString key(const test::Operator& o) const
    {
        return file(QString::fromStdString(o.label) + ".key",
                    QByteArray::fromStdString(base::Crypto::toBase64(o.pair.secretKey)));
    }

    int count(const char* path, const char* list) const
    {
        return int((*base::Json::parse(
            test::Fetch::run("GET", base().toStdString() + path, ::updraft::test::TestAdmin::kToken).body))[list]
                       .array()
                       .size());
    }

    int sent() const { return count("/admin/commands", "commands"); }

    bool nothingInstalled(const QString& machine) const;

    void install(const QString& version, const PushTarget& t = {})
    {
        desk.begin({ fleet::CommandAction::Install, "acme-app", version, std::nullopt, t });
    }

    static PushTarget only(const QString& id) { return { false, {}, { id.toStdString() } }; }
};
