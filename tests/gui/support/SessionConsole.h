#pragma once
// The operator's side of a session's end-to-end test: the Qt Quick console and the window it opens for one machine.
#include "QuickLook.h"

#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/fleet_ui/SessionWindow.h"
#include "updraft/fleet_ui/SessionWindows.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/secret_store/SecretStore.h"

#include <QSettings>

namespace updraft::test {

class SessionConsole {
public:
    using Kind = fleet::CommandAction;
    fleet_ui::QtFleetClient client;
    fleet_ui::ConsoleCore core{&client};
    std::unique_ptr<fleet_ui::FleetWindow> console;
    QSettings settings;
    Kind kind;
    QString machine, name;

    // known: this console has connected to the machine before.
    SessionConsole(Kind k, const std::string &url, const QString &ini, const QString &machineId, const QString &machineName, const std::string &machineKey, bool known)
        : settings(ini, QSettings::IniFormat), kind(k), machine(machineId), name(machineName)
    {
        UPDRAFT_COMPARE(client.setServer(QUrl(QString::fromStdString(url)), "admin-token"), QString());
        console = std::make_unique<fleet_ui::FleetWindow>(&core);
        sessions()->setSettings(&settings);
        settings.setValue("desk/operator", QStringLiteral("Alex from IT"));
        if (known) fleet_ui::DeskPins(&settings).set(machine, machineKey, name);
    }
    // A key ring of the test's own, before anything looks for a key. secret: saved in it.
    static void ring(const std::string &secret = {})
    {
        auto made = std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string());
        std::string why;
        if (!secret.empty()) REQUIRE_MESSAGE(made->add(secret, keys::Role::Commands, &why), why);
        keys::KeyRing::use(std::move(made));
    }
    fleet_ui::SessionWindows *sessions() const { return console->desk()->sessions(); }
    void open()
    {
        if (kind == Kind::Terminal) core.openTerminal(machine, name);
        else core.openDesktop(machine, name);
        REQUIRE(w());
        UPDRAFT_TRY(w()->isActive(), 5000);
    }
    QQuickWindow *w() const { return sessions()->window(kind, machine); }
    fleet_ui::SessionDesk *desk() const { return sessions()->desk(kind, machine); }
    QString problem() const { return desk()->problem(); }
    bool shown(const char *item) const { return QuickLook::item(w(), QLatin1String(item)) != nullptr; }
    bool click(const char *item) const { return QuickLook::click(w(), QLatin1String(item)); }
    QString text(const char *item) const { return QuickLook::text(w(), QLatin1String(item)); }
    void type(const QString &words) const
    {
        for (const QChar ch : words) QTest::keyClick(w(), ch.toLatin1());
    }
    // Into a field, in place of what is there.
    void write(const char *field, const QString &words) const
    {
        QQuickItem *f = QuickLook::item(w(), QLatin1String(field));
        REQUIRE_MESSAGE(f, field);
        f->forceActiveFocus();
        QMetaObject::invokeMethod(f, "selectAll");
        if (words.isEmpty()) QTest::keyClick(w(), Qt::Key_Backspace);
        else type(words);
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
