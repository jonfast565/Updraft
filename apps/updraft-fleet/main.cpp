// updraft-fleet: the fleet console. Talks to updraftfleetd's admin API.
#include "updraft/base/BuildVersion.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/quick_style/Graphics.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/FleetEvents.h"
#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/Recent.h"
#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/fleet_ui/ServerKeeper.h"
#include "updraft/secret_store/SecretStore.h"
#include "updraft/ui_style/Notifier.h"
#include "updraft/ui_style/TraySink.h"
#include "updraft/ui_style/Icons.h"

#include <iostream>
#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>
#include <QTimer>

using namespace updraft;

// The tray, and notifications through it. Without a tray (some Linux desktops) the window just behaves normally.
class Presence
{
public:
    explicit Presence(QSettings* settings)
        : m_sink(m_tray.tray()),
          m_notifier(&m_sink, settings)
    {
        const bool tray = fleet_ui::FleetTray::available();
        QApplication::setQuitOnLastWindowClosed(!tray);

        for (const auto& c : fleet_ui::FleetEvents::categories())
        {
            m_notifier.addCategory(c);
        }

        m_tray.muteAction()->setChecked(m_notifier.muted());
        QObject::connect(&m_notifier, &notify::Notifier::changed, &m_tray,
                         [this]
                         {
                             m_tray.muteAction()->setChecked(m_notifier.muted());
                         });
        QObject::connect(&m_tray, &fleet_ui::FleetTray::muteToggled, &m_notifier, &notify::Notifier::setMuted);
        QObject::connect(&m_tray, &fleet_ui::FleetTray::quitRequested, qApp, &QApplication::quit);

        if (tray)
        {
            m_tray.show();
        }
    }

    notify::Notifier* notifier() { return &m_notifier; }

    // The core raises notifications; `window` is what a click opens.
    void serve(fleet_ui::ConsoleCore* core, fleet_ui::FleetWindow* window)
    {
        QObject::connect(core, &fleet_ui::ConsoleCore::notificationRaised, &m_notifier,
                         [this](const notify::Notification& n)
                         {
                             m_notifier.notify(n);
                         });
        QObject::connect(&m_notifier, &notify::Notifier::clicked, window, &fleet_ui::FleetWindow::handleAction);
        m_tray.serve(core,
                     [window](const QString& action)
                     {
                         window->handleAction(action);
                     });
    }

private:
    fleet_ui::FleetTray m_tray;
    ui_style::TraySink m_sink;
    notify::Notifier m_notifier;
};

// The window on the console's core.
class Console
{
public:
    static int run(QApplication& app, QSettings& settings, const QUrl& url, const QString& token,
                   secret_store::SecretStore* store)
    {
        fleet_ui::QtFleetClient client;
        fleet_ui::ConsoleCore core(&client);
        core.session()->setStore(store);
        QObject::connect(&core, &fleet_ui::ConsoleCore::serverChosen, &core,
                         [&](const QUrl& u)
                         {
                             fleet_ui::SessionController::rememberServer(settings, u, client.token());
                         });
        QObject::connect(core.session(), &fleet_ui::SessionController::forgotten, &core,
                         [&settings]
                         {
                             settings.remove("token");
                         });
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
        QObject::connect(&app, &QApplication::aboutToQuit, &window,
                         [&]
                         {
                             window.saveView(settings);
                         });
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
};

int main(int argc, char** argv)
{
    const quick_style::Graphics graphics(argc, argv); // before everything it would have to wait for
    QApplication app(argc, argv);
    QApplication::setApplicationName("Updraft Fleet");
    QApplication::setApplicationVersion(base::BuildVersion::text());
    QGuiApplication::setDesktopFileName("updraft-fleet"); // Linux: the entry with its name and icon
    QApplication::setOrganizationName("Updraft");
    QApplication::setWindowIcon(ui_style::fleetIcon());
    QCommandLineParser p;
    p.addHelpOption();
    p.addVersionOption();
    p.addOptions(
        {
            { "server", "Fleet server address (otherwise the one used last time)", "url" },
            { "token-file", "File with the shared admin token (otherwise the sign-in from last time)", "file" }
        });
    p.process(app);

    QSettings settings;
    quick_style::Theme::instance()->keepIn(quick_style::Theme::sharedSettings());
    keys::KeyRing::useSystem();
    keys::KnownFleet::useSystem();
    fleet_ui::Recent::setSettings(&settings);
    QUrl url = QUrl(p.isSet("server") ? p.value("server") : settings.value("server").toString());
    const auto store = secret_store::SecretStore::system();
    fleet_ui::SessionController::moveOutOfSettings(settings, *store);
    std::string why;
    const auto given = p.isSet("token-file") ? base::SecretPrompt::fromFile(p.value("token-file").toStdString(), &why)
                                             : std::optional<std::string>();

    if (p.isSet("token-file") && !given)
    {
        std::cerr << "error: --token-file: " << why << "\n";
        return 2;
    }

    const QString token = p.isSet("token-file") ? QString::fromStdString(*given)
                                                : fleet_ui::SessionController::leftInSettings(settings, url);
    return Console::run(app, settings, url, token, store.get());
}
