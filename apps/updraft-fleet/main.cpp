// updraft-fleet: the fleet console. Talks to updraft-fleet-server's admin API.
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/ui_style/Notifier.h"
#include "updraft/ui_style/TraySink.h"
#include "updraft/ui_style/Icons.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QSettings>

using namespace updraft;

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("Updraft Fleet");
    QApplication::setOrganizationName("Updraft");
    QApplication::setWindowIcon(ui_style::fleetIcon());
    QCommandLineParser p;
    p.addHelpOption();
    p.addOptions({{"server", "Fleet server address (otherwise the one used last time)", "url"},
                  {"token", "Admin token (otherwise the one used last time)", "token"}});
    p.process(app);

    QSettings settings;
    QUrl url = QUrl(p.isSet("server") ? p.value("server") : settings.value("server").toString());
    QString token = p.isSet("token") ? p.value("token") : settings.value("token").toString();   // TODO: Keychain-backed storage

    fleet_ui::QtFleetClient client;
    fleet_ui::ConsoleWindow window(&client);
    QObject::connect(&window, &fleet_ui::ConsoleWindow::serverChosen, [&settings](const QUrl &u, const QString &t) {
        settings.setValue("server", u.toString());
        settings.setValue("token", t);
    });

    window.setKeysFile(settings.value("command_keys_file").toString());
    QObject::connect(&window, &fleet_ui::ConsoleWindow::keysFileChosen, [&settings](const QString &file) { settings.setValue("command_keys_file", file); });

    // Tray, and notifications through it. Without a tray (some Linux desktops) the window just behaves normally.
    const bool tray = fleet_ui::FleetTray::available();
    QApplication::setQuitOnLastWindowClosed(!tray);
    fleet_ui::FleetTray fleetTray;
    ui_style::TraySink sink(fleetTray.tray());
    notify::Notifier notifier(&sink, &settings);
    for (const auto &c : fleet_ui::FleetEvents::categories()) notifier.addCategory(c);
    window.setNotifier(&notifier);
    window.setRolloutPlans(QString::fromStdString(publish::PlanStore::defaultDir()));
    fleetTray.muteAction()->setChecked(notifier.muted());
    QObject::connect(&notifier, &notify::Notifier::changed, [&] { fleetTray.muteAction()->setChecked(notifier.muted()); });
    QObject::connect(&fleetTray, &fleet_ui::FleetTray::muteToggled, &notifier, &notify::Notifier::setMuted);
    QObject::connect(&window, &fleet_ui::ConsoleWindow::notificationRaised, [&](const notify::Notification &n) { notifier.notify(n); });
    QObject::connect(&notifier, &notify::Notifier::clicked, &window, &fleet_ui::ConsoleWindow::handleAction);
    QObject::connect(&window, &fleet_ui::ConsoleWindow::statusChanged, &fleetTray, &fleet_ui::FleetTray::setStatus);
    QObject::connect(&fleetTray, &fleet_ui::FleetTray::openRequested, [&] { window.handleAction("page:overview"); });
    QObject::connect(&fleetTray, &fleet_ui::FleetTray::attentionRequested, [&] { window.handleAction("page:overview"); });
    QObject::connect(&fleetTray, &fleet_ui::FleetTray::refreshRequested, &client, &fleet_ui::QtFleetClient::refresh);
    QObject::connect(&fleetTray, &fleet_ui::FleetTray::quitRequested, &app, &QApplication::quit);
    if (tray) fleetTray.show();

    window.settings()->setServer(url, token);
    if (!url.isEmpty() && !token.isEmpty()) window.settings()->connectButton()->click();
    window.show();
    return app.exec();
}
