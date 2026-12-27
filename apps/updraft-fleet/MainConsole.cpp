#include "MainConsole.h"

#include "Presence.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/fleet_ui/ServerKeeper.h"
#include "updraft/secret_store/SecretStore.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>
#include <QTimer>

using namespace updraft;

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

    if (!url.isEmpty() && !token.isEmpty())
    {
        core.connectWithToken(url, token.toUtf8());
    }
    else if (url.isEmpty() || !core.session()->resume(url))
    {
        core.session()->askToSignIn(url);
    }

    return app.exec();
}
