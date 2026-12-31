// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutsQuickWorld.h                                                                |
// | Description: The console's staged rollouts and commands on a real server, with three people who  |
// |              may approve different things.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../support/QuickLook.h"
#include "support/Fetch.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Test.h"
#include "support/ThisComputer.h"
#include "support/Wait.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/RolloutPlans.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_ui/FleetWindow.h"

#include <QDir>
#include <QJsonDocument>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

struct RolloutsQuickWorld
{
    QTemporaryDir dir;
    // `pair` is Kim's, who does the rollouts; two people sign scripts.
    test::Operator kim
    {
        "Kim",
        { "install", "rollback", "check-now" }
    };
    test::Operator alex
    {
        "Alex from IT",
        { "run-script" }
    };
    test::Operator sam
    {
        "Sam",
        { "run-script" }
    };
    base::Crypto::KeyPair pair = kim.pair;
    test::ThisComputer here; // knows no fleet yet
    test::TestFleet fleet = test::Operators::fleet({ &kim, &alex, &sam }, { "run-script" });
    FleetServer server
    {
        [this]
        {
            fleet.account(kim.id()).may.insert(fleet.account(kim.id()).may.end(),
                                               { Right::kPolicy, Right::kRelease });
            REQUIRE(QDir().mkpath(dir.filePath("updates")));
            REQUIRE((base::Fs::writeFileAtomic(path("root.pem"), fleet.root.front().pem()) &&
                     base::Fs::writeFileAtomic(path("updates/trust.json"), fleet.json()) &&
                     base::Fs::writeFileAtomic(path("updates/trust.json.sig"), fleet.sig())));

            FleetServer::Options options;
            options.rootFile = path("root.pem");
            options.updates.folder = path("updates");
            options.automation = { "bot", path("automation") };

            return options;
        }()
    };
    QtFleetClient client;
    ConsoleCore core{ &client };
    std::unique_ptr<RolloutPlans> plans;
    std::unique_ptr<FleetWindow> made;

    explicit RolloutsQuickWorld(bool knows = true);

    // This computer is told the fleet's root certificate.
    void learn()
    {
        test::ThisComputer::know(fleet);
        core.fleetTrust()->refresh();
    }

    QQuickWindow* w() const { return made->window(); }

    ConsoleDesk* desk() const { return made->desk(); }

    StagedDesk* staged() const { return desk()->rollouts()->staged(); }

    CommandsDesk* commands() const { return desk()->rollouts()->commands(); }

    std::string path(const char* name) const { return dir.filePath(name).toStdString(); }

    QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.port()); }

    static std::string machine(int i) { return "00000000000000" + std::to_string(10 + i); }

    void post(const std::string& report) const
    {
        UPDRAFT_COMPARE(
            test::Fetch::run("POST", base().toStdString() + "/v1/report", "", R"({"reports":[)" + report + "]}").status,
            200);
    }

    void state(int i, const std::string& version) const
    {
        post(R"({"type":"state","machine":")" + machine(i) +
             R"(","platform":"macos-arm64","agent":"1.2.0","host_groups":[")" + (i < 3 ? "canary" : "office") +
             R"("],"products":[{"product":"acme-app","installed":")" + version +
             R"(","channel":"stable","install_mode":"auto"}]})");
    }

    void installed(int i, bool well) const
    {
        post(R"({"machine":")" + machine(i) +
             R"(","product":"acme-app","from":"2.0.0","version":"2.1.0","kind":"update","outcome":")" +
             (well ? "succeeded" : "failed") + R"(","error_code":")" + (well ? "" : "health") + "\"}");
        state(i, well ? "2.1.0" : "2.0.0");
    }

    // 2.1.0 to the canaries, then everyone.
    QString plan(int soak = 60) const;

    void useKey() const
    {
        UPDRAFT_TRY(test::QuickLook::item(w(), "keyFile"), 5000);
        desk()->approving()->key()->use(QString::fromStdString(path("publisher.key")));
        UPDRAFT_COMPARE(desk()->approving()->key()->problem(), QString());
    }

    void approveFirst() const;

    void type(const QString& field, const QString& text) const;

    void look(const QString& name) const
    {
        test::Wait::wait(60);
        UPDRAFT_COMPARE(test::QuickLook::unnamed(w()), QString());
        test::QuickLook::snapBoth(w(), name);
    }

    fleet::Command command(fleet::CommandAction a, const std::string& product = {},
                           const std::string& version = {}) const;
};
