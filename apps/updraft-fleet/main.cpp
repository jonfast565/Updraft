// updraft-fleet: the fleet console. Talks to updraft-fleet-server's admin API.
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/secret_store/SecretStore.h"
#include "updraft/ui_style/Notifier.h"
#include "updraft/ui_style/TraySink.h"
#include "updraft/ui_style/Icons.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>

using namespace updraft;

// The tray, and notifications through it, for either window. Without a tray (some Linux desktops) the window just behaves normally.
class Presence {
public:
    explicit Presence(QSettings *settings) : m_sink(m_tray.tray()), m_notifier(&m_sink, settings)
    {
        const bool tray = fleet_ui::FleetTray::available();
        QApplication::setQuitOnLastWindowClosed(!tray);
        for (const auto &c : fleet_ui::FleetEvents::categories()) m_notifier.addCategory(c);
        m_tray.muteAction()->setChecked(m_notifier.muted());
        QObject::connect(&m_notifier, &notify::Notifier::changed, &m_tray, [this] { m_tray.muteAction()->setChecked(m_notifier.muted()); });
        QObject::connect(&m_tray, &fleet_ui::FleetTray::muteToggled, &m_notifier, &notify::Notifier::setMuted);
        QObject::connect(&m_tray, &fleet_ui::FleetTray::quitRequested, qApp, &QApplication::quit);
        if (tray) m_tray.show();
    }
    notify::Notifier *notifier() { return &m_notifier; }
    // `from` raises notifications and says how the fleet is; `window` is what a click opens.
    template <class From, class Window> void serve(From *from, Window *window, fleet_ui::ConsoleCore *core)
    {
        QObject::connect(from, &From::notificationRaised, &m_notifier, [this](const notify::Notification &n) { m_notifier.notify(n); });
        QObject::connect(from, &From::statusChanged, &m_tray, &fleet_ui::FleetTray::setStatus);
        QObject::connect(&m_notifier, &notify::Notifier::clicked, window, &Window::handleAction);
        using Tray = fleet_ui::FleetTray;
        QObject::connect(&m_tray, &Tray::openRequested, window, [window] { window->handleAction("open"); });
        QObject::connect(&m_tray, &Tray::attentionRequested, window, [window] { window->handleAction("attention"); });
        QObject::connect(&m_tray, &Tray::pageRequested, window, &Window::handleAction);
        QObject::connect(&m_tray, &Tray::sendRequested, window, [window, core] {
            window->handleAction("open");
            if (core->operatorOrSay()) core->openPush(fleet::CommandAction::Install, {});
        });
        QObject::connect(&m_tray, &Tray::signInRequested, window, [window, core] {
            window->handleAction("open");
            core->session()->askToSignIn();
        });
        QObject::connect(&m_tray, &fleet_ui::FleetTray::refreshRequested, core->client(), &fleet_ui::QtFleetClient::refresh);
    }

private:
    fleet_ui::FleetTray m_tray;
    ui_style::TraySink m_sink;
    notify::Notifier m_notifier;
};

// The new window on the console's core.
class QuickConsole {
public:
    static int run(QApplication &app, QSettings &settings, const QUrl &url, const QString &token, secret_store::SecretStore *store)
    {
        fleet_ui::QtFleetClient client;
        fleet_ui::ConsoleCore core(&client);
        core.session()->setStore(store);
        QObject::connect(&core, &fleet_ui::ConsoleCore::serverChosen, &core, [&](const QUrl &u) { fleet_ui::SessionController::rememberServer(settings, u, client.token()); });
        QObject::connect(core.session(), &fleet_ui::SessionController::forgotten, &core, [&settings] { settings.remove("token"); });
        core.keysFile()->setFile(settings.value("command_keys_file").toString());
        core.scriptDesk()->setDraftsDir(QFileInfo(QString::fromStdString(publish::PlanStore::defaultDir())).path() + "/scripts");
        core.privateScripts()->setKnownFile(QString::fromStdString(sealed_script::KnownMachines::defaultFile()));
        fleet_ui::FleetWindow window(&core);
        window.restoreView(settings);
        Presence presence(&settings);
        presence.serve(&core, &window, &core);
        QObject::connect(&window, &fleet_ui::FleetWindow::quitRequested, &app, &QApplication::quit);
        QObject::connect(&app, &QApplication::aboutToQuit, &window, [&] { window.saveView(settings); });
        window.show();
        if (!url.isEmpty() && !token.isEmpty()) core.connectWithToken(url, token.toUtf8());
        else if (url.isEmpty() || !core.session()->resume(url)) core.session()->askToSignIn(url);
        return app.exec();
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("Updraft Fleet");
    QApplication::setOrganizationName("Updraft");
    QApplication::setWindowIcon(ui_style::fleetIcon());
    QCommandLineParser p;
    p.addHelpOption();
    p.addOptions({{"server", "Fleet server address (otherwise the one used last time)", "url"},
                  {"token", "The shared admin token (otherwise the sign-in from last time)", "token"},
                  {"quick", "Open the new window (not all pages are in it yet)"}});
    p.process(app);

    QSettings settings;
    keys::KeyRing::useSystem();
    fleet_ui::Recent::setSettings(&settings);
    QUrl url = QUrl(p.isSet("server") ? p.value("server") : settings.value("server").toString());
    const auto store = secret_store::SecretStore::system();
    fleet_ui::SessionController::moveOutOfSettings(settings, *store);
    const QString token = p.isSet("token") ? p.value("token") : fleet_ui::SessionController::leftInSettings(settings, url);

    if (p.isSet("quick")) return QuickConsole::run(app, settings, url, token, store.get());

    fleet_ui::QtFleetClient client;
    fleet_ui::ConsoleWindow window(&client);
    window.session()->setStore(store.get());
    QObject::connect(&window, &fleet_ui::ConsoleWindow::serverChosen, [&](const QUrl &u) { fleet_ui::SessionController::rememberServer(settings, u, client.token()); });
    QObject::connect(window.session(), &fleet_ui::SessionController::forgotten, [&settings] { settings.remove("token"); });

    window.packager()->setSettings(&settings);
    window.publishing()->setSettings(&settings);
    window.rotation()->setRecord(QString::fromStdString(rotation::RotationRecord::systemFile()));
    window.restoreView(settings);
    QObject::connect(&app, &QApplication::aboutToQuit, &window, [&] { window.saveView(settings); });
    window.setKeysFile(settings.value("command_keys_file").toString());
    QObject::connect(&window, &fleet_ui::ConsoleWindow::keysFileChosen, [&settings](const QString &file) { settings.setValue("command_keys_file", file); });

    Presence presence(&settings);
    window.setNotifier(presence.notifier());
    presence.serve(&window, &window, window.core());
    window.setRolloutPlans(QString::fromStdString(publish::PlanStore::defaultDir()));
    window.setScriptDrafts(QFileInfo(QString::fromStdString(publish::PlanStore::defaultDir())).path() + "/scripts");
    window.setMachineKeys(QString::fromStdString(sealed_script::KnownMachines::defaultFile()));

    window.settings()->setServer(url);
    window.show();
    if (!url.isEmpty() && !token.isEmpty()) window.connectWithToken(url, token.toUtf8());
    else if (url.isEmpty() || !window.session()->resume(url)) window.session()->askToSignIn(url);
    return app.exec();
}
