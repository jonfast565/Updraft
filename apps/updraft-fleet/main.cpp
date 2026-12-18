// updraft-fleet: the fleet console. Talks to updraft-fleet-server's admin API.
#include "updraft/fleet_client/FleetClient.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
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
    QApplication::setWindowIcon(ui_style::brandIcon());
    QCommandLineParser p;
    p.addHelpOption();
    p.addOptions({{"server", "Fleet server address (otherwise the one used last time)", "url"},
                  {"token", "Admin token (otherwise the one used last time)", "token"}});
    p.process(app);

    QSettings settings;
    QUrl url = QUrl(p.isSet("server") ? p.value("server") : settings.value("server").toString());
    QString token = p.isSet("token") ? p.value("token") : settings.value("token").toString();   // TODO: Keychain-backed storage

    fleet_client::FleetClient client;
    fleet_ui::ConsoleWindow window(&client);
    QObject::connect(&window, &fleet_ui::ConsoleWindow::serverChosen, [&settings](const QUrl &u, const QString &t) {
        settings.setValue("server", u.toString());
        settings.setValue("token", t);
    });
    window.settings()->setServer(url, token);
    if (!url.isEmpty() && !token.isEmpty()) window.settings()->connectButton()->click();
    window.show();
    return app.exec();
}
