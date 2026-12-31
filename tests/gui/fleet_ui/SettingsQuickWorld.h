// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsQuickWorld.h                                                                |
// | Description: The console's settings page on a computer of its own, walked through by clicks and  |
// |              keys.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../support/QuickLook.h"
#include "Computer.h"
#include "SettingsQuickSink.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/base/Fs.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/Publishing.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/secret_store/MemoryStore.h"

#include <QDir>
#include <QMetaProperty>
#include <QSettings>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;

struct SettingsQuickWorld : Computer
{
    std::unique_ptr<FleetServer> server;
    QtFleetClient client;
    ConsoleCore core{ &client };
    QSettings settings{ dir.filePath("s.ini"), QSettings::IniFormat };
    Publishing publishing;
    SettingsQuickSink sink;
    notify::Notifier notifier{ &sink, &settings };
    secret_store::MemoryStore sessions;
    std::unique_ptr<FleetWindow> made;

    SettingsQuickWorld();

    void connect(accounts::Role role = accounts::Role::Admin); // signed in as TestAdmin, with that role

    void publish(const test::TestFleet& f) const
    {
        REQUIRE((base::Fs::writeFileAtomic(path("updates/trust.json"), f.json()) &&
                 base::Fs::writeFileAtomic(path("updates/trust.json.sig"), f.sig())));
    }

    QQuickWindow* w() const { return made->window(); }

    fleet_ui::SettingsDesk* desk() const { return made->desk()->settings(); }

    KeysDesk* keys() const { return made->desk()->keys(); }

    void openKey(const QString& key) const
    {
        made->desk()->openKey(key);
        test::QuickLook::settle();
        UPDRAFT_COMPARE(test::QuickLook::text(w(), "keyTitle"), keys()->title());
    }

    void open(const QString& section) const
    {
        REQUIRE(test::QuickLook::click(w(), "section-" + section));
        UPDRAFT_COMPARE(desk()->chosen(), section);
        UPDRAFT_COMPARE(test::QuickLook::text(w(), "settingsTitle"), desk()->title());
    }

    void type(const QString& field, const QString& text) const;

    // Which control has the keyboard.
    QString focused() const
    {
        const QQuickItem* item = w()->activeFocusItem();

        return item ? item->objectName() : QString();
    }

    void tabTo(const QString& name) const;

    void answer(const char* button) const
    {
        UPDRAFT_TRY(test::QuickLook::item(w(), button), 5000);
        REQUIRE(test::QuickLook::click(w(), button));
        UPDRAFT_TRY(!test::QuickLook::item(w(), button), 5000);
    }

    void look(const QString& name) const
    {
        test::Wait::wait(60);
        UPDRAFT_COMPARE(test::QuickLook::unnamed(w()), QString());
        test::QuickLook::snapBoth(w(), name);
    }
};
