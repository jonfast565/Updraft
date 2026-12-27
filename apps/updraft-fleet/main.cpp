// updraft-fleet: the fleet console. Talks to updraftfleetd's admin API.
#include "MainConsole.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/Recent.h"
#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/fleet_ui/ServerKeeper.h"
#include "updraft/quick_style/Graphics.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/secret_store/SecretStore.h"
#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/TraySink.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSettings>
#include <QTimer>

#include <iostream>

using namespace updraft;

int main(int argc, char** argv)
{
    const quick_style::Graphics graphics(argc, argv); // before everything it would have to wait for
    QApplication app(argc, argv);
    QApplication::setApplicationName("Updraft Fleet");
    QApplication::setApplicationVersion(base::BuildVersion::text());
    QGuiApplication::setDesktopFileName("updraft-fleet"); // Linux: the entry with its name and icon
    QApplication::setOrganizationName("Updraft");
    QApplication::setWindowIcon(ui_style::fleetIcon());
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions(
        {
            { "server", "Fleet server address (otherwise the one used last time)", "url" },
            { "token-file", "File with the shared admin token (otherwise the sign-in from last time)", "file" }
        });
    parser.process(app);

    QSettings settings;
    quick_style::Theme::instance()->keepIn(quick_style::Theme::sharedSettings());
    keys::KeyRing::useSystem();
    keys::KnownFleet::useSystem();
    fleet_ui::Recent::setSettings(&settings);
    QUrl url = QUrl(parser.isSet("server") ? parser.value("server") : settings.value("server").toString());
    const auto store = secret_store::SecretStore::system();
    fleet_ui::SessionController::moveOutOfSettings(settings, *store);
    std::string why;
    const auto given = parser.isSet("token-file")
                           ? base::SecretPrompt::fromFile(parser.value("token-file").toStdString(), &why)
                           : std::optional<std::string>();

    if (parser.isSet("token-file") && !given)
    {
        std::cerr << "error: --token-file: " << why << "\n";
        return 2;
    }

    const QString token = parser.isSet("token-file") ? QString::fromStdString(*given)
                                                     : fleet_ui::SessionController::leftInSettings(settings, url);
    return MainConsole::run(app, settings, url, token, store.get());
}
