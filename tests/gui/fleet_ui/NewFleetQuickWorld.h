// +--------------------------------------------------------------------------------------------------+
// | File:        NewFleetQuickWorld.h                                                                |
// | Description: The console on a computer that works for no fleet yet, taken through founding one.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/QuickLook.h"
#include "support/LastingStore.h"
#include "support/ServerProcess.h"
#include "support/ThisComputer.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/people_ui/NewFleetDesk.h"

#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

struct NewFleetQuickWorld
{
    static inline const QString kPassword = QStringLiteral("a few good words");

    test::ThisComputer here; // works for no fleet yet
    QTemporaryDir dir;
    std::shared_ptr<test::LastingStore> store = std::make_shared<test::LastingStore>();
    std::shared_ptr<test::ServerProcess> server = std::make_shared<test::ServerProcess>();
    secret_store::MemoryStore sessions;
    QtFleetClient client;
    ConsoleCore core{ &client };
    std::unique_ptr<FleetWindow> made;
    QString picked; // what the file dialog answers
    int port = test::ServerProcess::freePort();

    NewFleetQuickWorld();

    std::string folder() const { return dir.filePath("fleet").toStdString(); }

    QQuickWindow* w() const { return made->window(); }

    NewFleetDesk* desk() const { return made->desk()->newFleet(); }

    MyAccountDesk* me() const { return made->desk()->me(); }

    QQuickItem* item(const char* name) const { return test::QuickLook::item(w(), name); }

    void click(const char* name) const
    {
        UPDRAFT_TRY_MESSAGE(test::QuickLook::enabled(w(), name), name, 5000);
        test::Wait::wait(60);
        REQUIRE_MESSAGE(test::QuickLook::click(w(), name), name);
    }

    void type(const char* field, const QString& text) const;

    void look(const char* name) const
    {
        test::Wait::wait(60);
        UPDRAFT_COMPARE(test::QuickLook::unnamed(w()), QString());
        test::QuickLook::snapBoth(w(), name);
    }

    void fillIn() const
    {
        type("fleetNameField", "Example Ltd");
        type("newUser", "alex");
        type("newPerson", "Alex from IT");
        type("firstPassword", kPassword);
        type("firstPasswordAgain", kPassword);
    }

    void secondFactor() const;
};
