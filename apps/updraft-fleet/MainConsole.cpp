#include "MainConsole.h"

#include "Presence.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/Publishing.h"
#include "updraft/console_core/RolloutPlans.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/fleet_client/SavedSession.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/Recent.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/fleet_ui/FoundServers.h"
#include "updraft/fleet_ui/ServerKeeper.h"
#include "updraft/fleet_ui/SignInModel.h"
#include "updraft/help_ui/HelpViewer.h"
#include "updraft/quick_style/PaneSizes.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/secret_store/SecretStore.h"
#include "updraft/ui_style/Icons.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>
#include <QThread>
#include <QTimer>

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
    parser.addOption({ "server", "Fleet server address (otherwise the one used last time)", "url" });
    parser.process(app);

    QSettings settings;

    quick_style::Theme::instance()->keepIn(quick_style::Theme::sharedSettings());
    quick_style::PaneSizes::instance()->keepIn(quick_style::Theme::sharedSettings());
    keys::KeyRing::useSystem();
    keys::KnownFleet::useSystem();
    fleet_ui::Recent::setSettings(&settings);
    fleet_ui::SignInModel::useSystem();
    fleet_ui::FoundServers::useSystem();

    QUrl url = QUrl(parser.isSet("server") ? parser.value("server") : settings.value("server").toString());
    const auto store = secret_store::SecretStore::system();

    return run(app, settings, url, store);
}

// With the sign-in from last time, else the console asks. macOS may ask its user before it hands that out, for as long
// as they like: that happens on a thread of its own, and the window is there meanwhile and can be closed.
QThread* MainConsole::signIn(fleet_ui::ConsoleCore& core, const QUrl& url,
                             std::shared_ptr<secret_store::SecretStore> store)
{
    const auto unlock = [store = std::move(store), server = url.toEncoded().toStdString()]
    {
        fleet_client::SavedSession::token(*store, server);
    };

    const auto explained = std::make_shared<bool>(false);

    const auto resume = [&core, url, explained]
    {
        if (*explained)
        {
            core.showNotice({}, ui_style::Tone::None);
        }

        if (url.isEmpty() || !core.session()->resume(url))
        {
            core.session()->askToSignIn(url);
        }
    };

    QThread* thread = QThread::create(unlock);

    const auto explain = [&core, thread, explained]
    {
        if (thread->isRunning())
        {
            *explained = true;

            core.showNotice(QObject::tr("Your computer asks whether Updraft may read its keys. Choose Always Allow."),
                            ui_style::Tone::Accent);
        }
    };

    QObject::connect(thread, &QThread::finished, &core, resume);
    QTimer::singleShot(1500, &core, explain);
    thread->start();
    return thread;
}

int MainConsole::run(QApplication& app, QSettings& settings, const QUrl& url,
                     const std::shared_ptr<secret_store::SecretStore>& store)
{
    fleet_ui::QtFleetClient client;
    fleet_ui::ConsoleCore core(&client);

    core.session()->setStore(store.get());

    const auto onServerChosen = [&](const QUrl& u)
    {
        settings.setValue("server", u.toString());
    };

    QObject::connect(&core, &fleet_ui::ConsoleCore::serverChosen, &core, onServerChosen);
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

    const help_ui::HelpViewer help(&settings); // before the window, which offers it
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

    QThread* asking = signIn(core, url, store);
    const int code = app.exec();

    if (asking->wait(0))
    {
        delete asking;
    } // else the system still waits for an answer, and the thread ends with the program

    return code;
}
