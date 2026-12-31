// +--------------------------------------------------------------------------------------------------+
// | File:        ConsoleCoreWorld.h                                                                  |
// | Description: The console's core without a window, on a real server, noting what it asks, says    |
// |              and notifies.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../support/QtTestUtil.h"
#include "Ring.h"
#include "support/Fetch.h"
#include "support/Test.h"
#include "support/TestAdmin.h"
#include "support/Vouching.h"
#include "updraft/base/Fs.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/db/Database.h"
#include "updraft/keys/KeyRef.h"

#include <QDir>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

struct ConsoleCoreWorld
{
    using VmOp = fleet::VmEntry::Op;
    static inline const QString kId = "0123456789abcdef";

    QTemporaryDir dir;
    std::unique_ptr<FleetServer> server;
    QtFleetClient client;
    ConsoleCore core{ &client };
    QStringList asked;
    QStringList said;
    QString warned;
    keys::KeyRef answer; // what the person signs with; none: they said no
    QList<notify::Notification> told;
    qint64 serial = 0; // each command after the one before, as the console counts them

    qint64 next() { return serial = std::max<qint64>(serial, QDateTime::currentSecsSinceEpoch()) + 1; }

    explicit ConsoleCoreWorld(const test::TestFleet* fleet = nullptr);

    void publish(const test::TestFleet& f) const
    {
        const std::string at = dir.filePath("updates/trust.json").toStdString();

        REQUIRE((base::Fs::writeFileAtomic(at, f.json()) && base::Fs::writeFileAtomic(at + ".sig", f.sig())));
    }

    // Alex says that this is the lab host: before that its name is the server's word, and nothing goes on a click.
    void vouched(const Ring& r)
    {
        test::Vouching::by(r.fleet, r.alex, *server, kId.toStdString(), "Lab host");
        core.joinDesk()->load();
        UPDRAFT_TRY_COMPARE(core.joinDesk()->doubt(kId), QString(), 10000);
    }

    void refresh(int machines)
    {
        client.refresh();
        UPDRAFT_TRY_COMPARE(int(client.machines().size()), machines, 10000);
    }

    std::string file() const { return dir.filePath("fleet.sqlite").toStdString(); }

    void lastSeenAMonthAgo(const std::string& id) const // behind the server's back
    {
        std::string err;
        const auto db = db::Database::open("sqlite://" + file(), &err);

        REQUIRE_MESSAGE(db, err);
        REQUIRE(db->execute("UPDATE machine_telemetry SET received = ? WHERE machine = ?",
                            { base::Time::toIso(base::Time::now() - std::chrono::days(30)), id }));
    }

    std::string base() const { return "http://127.0.0.1:" + std::to_string(server->port()); }

    test::Fetch::Answer call(const std::string& method, const std::string& path, const std::string& body = {}) const
    {
        return test::Fetch::run(method, base() + path, ::updraft::test::TestAdmin::kToken, body);
    }

    void report(const std::string& entry) const
    {
        const auto result = test::Fetch::run("POST", base() + "/v1/report", "", R"({"reports":[)" + entry + "]}");

        REQUIRE_MESSAGE((result.status == 200 && (*base::Json::parse(result.body))["accepted"].asInt() == 1),
                        result.body);
    }

    void machine(const QString& id, const std::string& label, const std::string& facts = "{}") const
    {
        report(R"({"type":"telemetry","machine":")" + id.toStdString() +
               R"(","platform":"macos-arm64","agent":"1.2.0","label":")" + label + R"(","facts":)" + facts + "}");
    }

    base::Json commands() const { return (*base::Json::parse(call("GET", "/admin/commands").body))["commands"]; }

    int sent() const { return int(commands().array().size()); }

    bool heard(const QString& part) const
    {
        const auto matches = [&](const QString& t)
        {
            return t.contains(part);
        };

        return std::ranges::any_of(said, matches);
    }

    void vm(VmOp op, const QString& name, const QString& snapshot = {});
};
