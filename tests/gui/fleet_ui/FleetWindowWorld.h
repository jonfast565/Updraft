// +--------------------------------------------------------------------------------------------------+
// | File:        FleetWindowWorld.h                                                                  |
// | Description: A server with three machines and three people, and the window looking at it.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../accounts/AccountsServer.h"
#include "../support/QuickLook.h"
#include "updraft/base/Time.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/db/Database.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/secret_store/MemoryStore.h"

#include <QApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>

using namespace updraft;
using namespace updraft::fleet_ui;

// A server with three machines and three people, and the window looking at it.
struct FleetWindowWorld
{
    static inline const QString kLow = "0123456789abcdef";
    static inline const QString kRoomy = "fedcba9876543210";
    static inline const QString kSilent = "1234123412341234";

    QTemporaryDir dir;
    test::AccountsServer s{ dir.filePath("fleet.sqlite").toStdString() };
    QtFleetClient client;
    secret_store::MemoryStore store;
    ConsoleCore core{ &client };
    std::unique_ptr<FleetWindow> made;

    explicit FleetWindowWorld(bool machines = true);

    void reportAll() const
    {
        report(
            kLow, "Build Mac",
            R"({"disk.free_gb":4,"disk.total_gb":500,"disk.used_gb":496,"cpu.percent":12.5,"memory.total_gb":32,"memory.used_gb":11.4,"os.version":"macOS 27.2","disk.encrypted":true})");
        report(kRoomy, "Front desk", R"({"disk.free_gb":400,"os.version":"macOS 27.1"})");
        report(kSilent, "Lobby", R"({"cpu.percent":3})");
    }

    QQuickWindow* w() const { return made->window(); }

    ConsoleDesk* desk() const { return made->desk(); }

    MachinesDesk* machines() const { return desk()->machines(); }

    QUrl url() const { return QUrl(QString::fromStdString(s.base())); }

    void raw(const std::string& report) const
    {
        UPDRAFT_COMPARE(test::Fetch::run("POST", s.base() + "/v1/report", "", R"({"reports":[)" + report + "]}").status,
                        200);
    }

    void report(const QString& id, const std::string& label, const std::string& facts) const
    {
        raw(R"({"type":"telemetry","machine":")" + id.toStdString() +
            R"(","platform":"macos-arm64","agent":"1.2.0","label":")" + label + R"(","host_groups":["lab"],"facts":)" +
            facts + "}");
    }

    void lastSeenDaysAgo(const QString& machine, int days) const
    {
        std::string err;
        const auto db = db::Database::open("sqlite://" + dir.filePath("fleet.sqlite").toStdString(), &err);

        REQUIRE_MESSAGE(db, err);
        REQUIRE(db->execute("UPDATE machine_telemetry SET received = ? WHERE machine = ?",
                            { base::Time::toIso(base::Time::now() - std::chrono::days(days)), machine.toStdString() }));
    }

    void type(const QString& field, const QString& text) const;

    void signIn(const QString& user, const QString& password = test::AccountsServer::kPassword) const;

    void enter(const QString& user, int machinesThere = 3) const
    {
        signIn(user);
        UPDRAFT_TRY_COMPARE(machines()->total(), machinesThere, 10000);
        UPDRAFT_TRY(!test::QuickLook::item(w(), "password"), 5000);
    }

    void clickRow(const QString& id, Qt::KeyboardModifiers with = {}) const
    {
        UPDRAFT_TRY_MESSAGE(test::QuickLook::item(w(), "tick-" + id), qPrintable(id),
                            5000); // rows come with the next frame

        QQuickItem* tick = test::QuickLook::item(w(), "tick-" + id);

        test::Wait::wait(60);
        QTest::mouseClick(w(), Qt::LeftButton, with, tick->mapToScene(QPointF(60, tick->height() / 2)).toPoint());
        test::QuickLook::settle();
    }

    // Opens the send sheet, and waits until it has given the keyboard to its first control: after that it takes it from
    // nobody.
    SendDesk* openSend(const QString& action) const;

    void look(const QString& name) const
    {
        test::Wait::wait(60);
        UPDRAFT_COMPARE(test::QuickLook::unnamed(w()), QString());
        test::QuickLook::snapBoth(w(), name);
    }
};
