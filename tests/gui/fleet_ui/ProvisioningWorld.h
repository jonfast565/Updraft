// +--------------------------------------------------------------------------------------------------+
// | File:        ProvisioningWorld.h                                                                 |
// | Description: The forms that send network boot profiles and virtual machine lists, on a real      |
// |              server with a person's key.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../support/Me.h"
#include "support/Fetch.h"
#include "support/Test.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/BootProfilesForm.h"
#include "updraft/fleet_forms/VmListForm.h"
#include "updraft/fleet_ui/SendDesk.h"

#include <QFile>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

struct ProvisioningWorld
{
    static inline const QString kHost = "0123456789abcdef";
    static inline const QString kOther = "fedcba9876543210";

    QTemporaryDir dir;
    test::Me alex
    {
        "Alex"
    };
    FleetServer server
    {
        [this]
        {
            FleetServer::Options options;

            alex.serve(dir.path().toStdString(), &options);
            return options;
        }()
    };
    QtFleetClient client;
    ConsoleCore core{ &client };
    SendDesk desk{ &core };

    ProvisioningWorld();

    void refresh(int machines)
    {
        client.refresh();
        UPDRAFT_TRY_COMPARE(int(client.machines().size()), machines, 10000);
    }

    QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.port()); }

    void report(const QString& id, const std::string& name, const std::string& facts) const
    {
        const std::string body = R"({"reports":[{"type":"telemetry","machine":")" + id.toStdString() +
                                 R"(","platform":"linux-x64","agent":"1.2.0","label":")" + name + R"(","facts":)" +
                                 facts + "}]}";

        UPDRAFT_COMPARE(test::Fetch::run("POST", base().toStdString() + "/v1/report", "", body).status, 200);
    }

    QString file(const QString& name, const QByteArray& text) const
    {
        QFile currentFile(dir.filePath(name));

        REQUIRE(currentFile.open(QIODevice::WriteOnly));
        currentFile.write(text);
        return currentFile.fileName();
    }

    static std::string content(const QString& path)
    {
        QFile file(path);

        REQUIRE(file.open(QIODevice::ReadOnly));
        return file.readAll().toStdString();
    }

    BootProfilesForm* netboot()
    {
        desk.begin({ fleet::CommandAction::Netboot, {}, {}, std::nullopt, {} });
        return desk.formOf<BootProfilesForm>();
    }

    VmListForm* vms();

    // Signs and sends what is filled in, and gives back the command as the machine would read it.
    fleet::Command sent();
};
