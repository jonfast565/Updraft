#include "MainConsole.h"

#include "Presence.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/Recent.h"
#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/fleet_ui/ServerKeeper.h"
#include "updraft/fleet_ui/SignInModel.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/secret_store/SecretStore.h"
#include "updraft/ui_style/Icons.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>
#include <QTimer>

#include <iostream>

using namespace updraft;

int MainConsole::main(QApplication& app)
{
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
    fleet_ui::SignInModel::useSystem();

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

    return run(app, settings, url, token, store.get());
}

// With the token, else with the sign-in from last time, else the console asks.
void MainConsole::signIn(fleet_ui::ConsoleCore& core, const QUrl& url, const QString& token)
{
    if (!url.isEmpty() && !token.isEmpty())
    {
        core.connectWithToken(url, token.toUtf8());
    }
    else if (url.isEmpty() || !core.session()->resume(url))
    {
        core.session()->askToSignIn(url);
    }
}

int MainConsole::run(QApplication& app, QSettings& settings, const QUrl& url, const QString& token,
                     secret_store::SecretStore* store)
{
    fleet_ui::QtFleetClient client;
    fleet_ui::ConsoleCore core(&client);

    core.session()->setStore(store);

    const auto onServerChosen = [&](const QUrl& u)
    {
        fleet_ui::SessionController::rememberServer(settings, u, client.token());
    };

    QObject::connect(&core, &fleet_ui::ConsoleCore::serverChosen, &core, onServerChosen);

    const auto onForgotten = [&settings]
    {
        settings.remove("token");
    };

    QObject::connect(core.session(), &fleet_ui::SessionController::forgotten, &core, onForgotten);
    core.scriptDesk()->setDraftsDir(QFileInfo(QString::fromStdString(publish::PlanStore::defaultDir())).path() +
                                    "/scripts");
    core.scriptNames().keepIn(QFileInfo(QString::fromStdString(publish::PlanStore::defaultDir())).path() +
                              "/script-names.json");

    fleet_ui::Publishing publishing;

    publishing.setSettings(&settings);

    fleet_ui::RolloutPlans plans(&client, QString::fromStdString(publish::PlanStore::defaultDir()));

    plans.setPublishing(&publishing);
    core.follow(&publishing);
    core.follow(&plans);

    fleet_ui::FleetWindow window(&core);

    window.desk()->setPublishing(&publishing);

    fleet_ui::ServerKeeper keeper;

    QObject::connect(&keeper, &fleet_ui::ServerKeeper::notice, &core, &fleet_ui::ConsoleCore::showNotice);
    QTimer::singleShot(0, &keeper, qOverload<>(&fleet_ui::ServerKeeper::look));
    window.desk()->software()->keepIn(&settings);
    window.desk()->setRolloutPlans(&plans);
    window.desk()->packager()->setSettings(&settings);
    window.keepIn(&settings);
    window.restoreView(settings);

    Presence presence(&settings);

    presence.serve(&core, &window);
    window.desk()->settings()->setNotifier(presence.notifier());
    QObject::connect(&window, &fleet_ui::FleetWindow::quitRequested, &app, &QApplication::quit);

    const auto onAboutToQuit = [&]
    {
        window.saveView(settings);
    };

    QObject::connect(&app, &QApplication::aboutToQuit, &window, onAboutToQuit);
    window.show();
    signIn(core, url, token);
    return app.exec();
}
