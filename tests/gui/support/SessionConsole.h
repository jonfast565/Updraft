// +--------------------------------------------------------------------------------------------------+
// | File:        SessionConsole.h                                                                    |
// | Description: The operator's side of an end-to-end session test: the console and the window it    |
// |              opens for one machine.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The operator's side of a session's end-to-end test: the Qt Quick console and the window it opens for one machine.
#include "Me.h"
#include "QuickLook.h"
#include "support/AdminSession.h"
#include "support/Fetch.h"
#include "support/TestAdmin.h"
#include "support/Vouching.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/keys/MachineDesk.h"
#include "updraft/session_ui/SessionWindows.h"

#include <QSettings>

namespace updraft::test
{

class SessionConsole
{
public:
    using Kind = fleet::CommandAction;
    fleet_ui::QtFleetClient client;
    fleet_ui::ConsoleCore core{ &client };
    std::unique_ptr<fleet_ui::FleetWindow> console;
    QSettings settings;
    Kind kind;
    QString machine;
    QString name;

    SessionConsole(Kind k, const std::string& url, const QString& ini, const QString& machineId,
                   const QString& machineName)
        : settings(ini, QSettings::IniFormat),
          kind(k),
          machine(machineId),
          name(machineName)
    {
        UPDRAFT_COMPARE(client.setSession(QUrl(QString::fromStdString(url)), ::updraft::test::AdminSession::get()),
                        QString());
        console = std::make_unique<fleet_ui::FleetWindow>(&core);
        sessions()->setSettings(&settings);
    }

    static void noSavedKey()
    {
        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    // Whether a console that checks for itself takes the machine's key for its own.
    bool vouched(const QString& as = {}) const
    {
        const auto result = Fetch::run("GET", client.server().toString().toStdString() + "/admin/enrollment",
                                       ::updraft::test::TestAdmin::kToken, {});
        const auto all = keys::MachineDesk(keys::KeyRing::shared(), keys::KnownFleet::shared())
                             .read(base::Json::parse(result.body).value_or(base::Json()));

        REQUIRE_MESSAGE((all.size() == 1 && all[0].machine == machine.toStdString()), result.body);
        return all[0].standing == certs::EnrolledMachine::Standing::Vouched && all[0].called(as.toStdString());
    }

    fleet_ui::SessionWindows* sessions() const { return console->desk()->sessions(); }

    void open()
    {
        if (kind == Kind::Terminal)
        {
            core.openTerminal(machine, name);
        }
        else if (kind == Kind::Manage)
        {
            core.openManage(machine, name);
        }
        else if (kind == Kind::Files)
        {
            core.openFiles(machine, name);
        }
        else
        {
            core.openDesktop(machine, name);
        }

        REQUIRE(w());
        UPDRAFT_TRY(w()->isActive(), 5000);
    }

    QQuickWindow* w() const { return sessions()->window(kind, machine); }

    fleet_ui::SessionDesk* desk() const { return sessions()->desk(kind, machine); }

    QString problem() const { return desk()->problem(); }

    bool shown(const char* item) const { return QuickLook::item(w(), QLatin1String(item)) != nullptr; }

    bool click(const char* item) const { return QuickLook::click(w(), QLatin1String(item)); }

    QString text(const char* item) const { return QuickLook::text(w(), QLatin1String(item)); }

    void type(const QString& words) const
    {
        for (const QChar ch : words)
        {
            QTest::keyClick(w(), ch.toLatin1());
        }
    }

    // Into a field, in place of what is there.
    void write(const char* field, const QString& words) const
    {
        QQuickItem* item = QuickLook::item(w(), QLatin1String(field));

        REQUIRE_MESSAGE(item, field);
        item->forceActiveFocus();
        QMetaObject::invokeMethod(item, "selectAll");

        if (words.isEmpty())
        {
            QTest::keyClick(w(), Qt::Key_Backspace);
        }
        else
        {
            type(words);
        }

        QuickLook::settle();
    }

    // Answers a sheet with the button that says so.
    void answer(bool yes) const
    {
        Wait::wait(250);
        REQUIRE(QuickLook::click(w(), yes ? QStringLiteral("yes") : QStringLiteral("no")));
        Wait::wait(250);
    }
};

} // namespace updraft::test
