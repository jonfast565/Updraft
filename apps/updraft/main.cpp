// updraft — tray / menu-bar app and main window. Talks to a running updraftd; with --embedded-agent it hosts the
// agent engine in-process (single-user machines, development).
#include "EmbeddedAgent.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/agent/SettingChoices.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/CommandLine.h"
#include "updraft/io/QtReactor.h"
#include "updraft/quick_style/Graphics.h"
#include "updraft/ui/AgentWindow.h"
#include "updraft/ui/AppLife.h"
#include "updraft/ui/DeskController.h"
#include "updraft/ui/MakesRoom.h"
#include "updraft/ui/MessageController.h"
#include "updraft/ui/QuitSignals.h"
#include "updraft/ui/SingleInstance.h"
#include "updraft/ui/RestartController.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui/WindowPlatform.h"
#include "updraft/ui_style/Icons.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDateTime>
#include <QFileInfo>
#include <QMessageBox>
#include <QProcess>

#include <iostream>
#include <string_view>

#ifdef __APPLE__
#include "updraft/desk_helper/HelperMain.h"
#include <dlfcn.h>
#endif

using namespace updraft;

#ifdef __APPLE__
// What the agent starts this program for on a Mac (agent::SessionHelper), without any window: macOS lets only the app that was allowed to see the
// screen see it, so the helper is the app itself.
class AgentsErrand
{
public:
    static bool is(int argc, char** argv)
    {
        return argc > 1 &&
               (std::string_view(argv[1]) == "--unattended" || std::string_view(argv[1]) == "--lock-screen");
    }

    static int run(int argc, char** argv)
    {
        if (std::string_view(argv[1]) == "--unattended")
        {
            return desk_helper::HelperMain::run({ argv + 2, argv + argc });
        }

        void* login = ::dlopen("/System/Library/PrivateFrameworks/login.framework/Versions/Current/login", RTLD_LAZY);
        const auto lock = login ? reinterpret_cast<int (*)()>(::dlsym(login, "SACLockScreenImmediate")) : nullptr;
        return lock ? lock() : 1;
    }
};
#endif

// The agent inside this window is this program, so the window runs it for what it would have updraftd do.
class EmbeddedErrand
{
public:
    static bool is(int argc, char** argv)
    {
        return argc > 1 &&
               (std::string_view(argv[1]) == "settings-apply" || std::string_view(argv[1]) == "setting-choices");
    }

    static int run(int argc, char** argv)
    {
        if (std::string_view(argv[1]) == "setting-choices")
        {
            std::cout << agent::SettingChoices::here().dump() << std::endl;
            return 0;
        }

        base::CommandLine c("updraft", "Changes the settings of the agent inside the window");
        c.positionals(1, 1, "settings-apply")
            .add({ "config", "file", "The settings file" })
            .add({ "changes", "file", "What to change" })
            .add({ "sha256", "hash", "Of that file" });

        std::string why;
        if (!c.parse(argc, argv, &why))
        {
            std::cerr << "error: " << why << std::endl;
            return 3;
        }

        return agent::OwnFile::run(c.value("config"), c.value("changes"), c.value("sha256"));
    }
};

int main(int argc, char** argv)
{
    if (EmbeddedErrand::is(argc, argv))
    {
        return EmbeddedErrand::run(argc, argv);
    }

#ifdef __APPLE__
    if (AgentsErrand::is(argc, argv))
    {
        return AgentsErrand::run(argc, argv);
    }
#endif

    const quick_style::Graphics graphics(argc, argv, { "--show" }); // before everything it would have to wait for
    ui::WindowPlatform::choose();
    QApplication app(argc, argv);
    ui::WindowPlatform::chosen();
    QApplication::setApplicationName("Updraft");
    QApplication::setApplicationVersion(base::BuildVersion::text());
    QGuiApplication::setDesktopFileName("updraft");     // Linux: the entry with its name and icon
    QApplication::setWindowIcon(ui_style::brandIcon()); // dialogs and the window fallback (Linux, Windows taskbar)
    QApplication::setQuitOnLastWindowClosed(false);     // lives in the tray
    QCommandLineParser p;
    p.addHelpOption();
    p.addVersionOption();
    p.addOptions(
    {
        { "embedded-agent", "Run the update agent inside this process (user scope)" },
        { "config", "Agent configuration for --embedded-agent", "file" },
        { "socket", "Connect to this IPC socket instead of the default agents", "name" },
        { "show", "Open the main window at startup" }
    });
    p.process(app);
    ui::SingleInstance instance;

    if (!p.isSet("socket") && !p.isSet("embedded-agent") && !instance.claim())
    {
        return 0; // the running one shows itself
    }

    io::QtReactor reactor; // the embedded agent's loop (before it, so it goes last)
    std::unique_ptr<EmbeddedAgent> embedded;
    QStringList candidates =
        p.isSet("socket")
            ? QStringList{ p.value("socket") }
            : QStringList
            {
                QString::fromStdString(base::AppPaths::ipcSocketName(base::AppPaths::Scope::System)),
                QString::fromStdString(base::AppPaths::ipcSocketName(base::AppPaths::Scope::User))
            };

    if (p.isSet("embedded-agent"))
    {
        embedded = std::make_unique<EmbeddedAgent>(reactor, p.value("config").toStdString());

        if (std::string why; !embedded->start(&why))
        {
            QMessageBox::critical(nullptr, "Updraft",
                                  QStringLiteral("Embedded agent: %1").arg(QString::fromStdString(why)));
            return 1;
        }

        candidates = { QString::fromStdString(embedded->name()) };
    }

    quick_style::Theme::instance()->keepIn(quick_style::Theme::sharedSettings());
    ui::QtAgentClient agentClient(candidates);
    ui::TrayController tray(&agentClient);
    ui::AgentWindow window(&agentClient, tray.notifier());
    ui::SoftwareDesk* software = window.desk()->software();
    software->keepIn(quick_style::Theme::sharedSettings());
    QObject::connect(window.desk(), &ui::AgentDesk::changed, &tray,
                     [&tray, &window]
                     {
                         tray.setPortal(window.desk()->managed(), window.desk()->software()->offered());
                     });
    QObject::connect(&tray, &ui::TrayController::softwareRequested, &window,
                     [&window]
                     {
                         window.showPlace(ui::AgentDesk::Software);
                     });
    QObject::connect(window.desk()->help(), &ui::HelpDesk::changed, &tray,
                     [&tray, &window]
                     {
                         tray.setHelp(window.desk()->help()->offered());
                     });
    QObject::connect(window.desk()->rights(), &ui::RightsDesk::changed, &tray,
                     [&tray, &window]
                     {
                         const ui::RightsDesk* r = window.desk()->rights();
                         tray.setRights(r->running() ? r->line() : QString());
                     });
    QObject::connect(&tray, &ui::TrayController::helpRequested, &window,
                     [&window]
                     {
                         window.showPlace(ui::AgentDesk::Computer);
                         window.desk()->help()->begin();
                     });
    QObject::connect(&tray, &ui::TrayController::checkRequested, software, &ui::SoftwareDesk::check);
    ui::DeskController::Options deskOptions;
    ui::DeskController desk(candidates, tray.notifier(),
                            deskOptions); // screen sharing, when an agent's owner turned it on
    ui::RestartController restarts(candidates, tray.notifier());
    tray.insertUnderStatus(restarts.menuAction());
    ui::MessageController messages(candidates, tray.notifier());
    tray.insertUnderStatus(messages.menuAction());
    QObject::connect(&tray, &ui::TrayController::openWindowRequested, &window, &ui::AgentWindow::show);
    QObject::connect(&tray, &ui::TrayController::productRequested, &window, &ui::AgentWindow::showProduct);
    QObject::connect(&tray, &ui::TrayController::historyRequested, &window,
                     [&window]
                     {
                         window.showPlace(ui::AgentDesk::History);
                     });
    QObject::connect(&tray, &ui::TrayController::computerRequested, &window,
                     [&window]
                     {
                         window.showPlace(ui::AgentDesk::Computer);
                     });
    QObject::connect(&tray, &ui::TrayController::settingsRequested, &window,
                     [&window]
                     {
                         window.showPlace(ui::AgentDesk::Settings);
                     });
    QObject::connect(&instance, &ui::SingleInstance::showRequested, &window, &ui::AgentWindow::show);
    QObject::connect(&tray, &ui::TrayController::quitRequested, &app, &QApplication::quit);
    QObject::connect(&tray, &ui::TrayController::notificationSettingsRequested, &window,
                     &ui::AgentWindow::showNotifications);
    QObject::connect(&window, &ui::AgentWindow::quitRequested, &app, &QApplication::quit);
    ui::AppLife life(
    {
        [&tray]
        {
            return tray.reachable();
        },
        [&desk, &embedded]
        {
            return desk.running() || (embedded && embedded->busy());
        }
    });
    QObject::connect(&window, &ui::AgentWindow::closed, &life, &ui::AppLife::check);
    QObject::connect(&life, &ui::AppLife::quit, &app, &QApplication::quit);

    ui::MakesRoom::Facts room
    {
        QApplication::applicationFilePath(),
        [&desk, &embedded]
        {
            return desk.running() || (embedded && embedded->busy());
        },
        {}
    };

#ifdef _WIN32
    const QDateTime made = QFileInfo(room.program).lastModified();
    room.replaced = [made, program = room.program]
    {
        const QFileInfo now(program);
        return now.exists() && now.lastModified() != made;
    };
#endif

    ui::MakesRoom makesRoom(&agentClient, room);
    QObject::connect(&makesRoom, &ui::MakesRoom::quit, &app, &QApplication::quit);
    QObject::connect(&makesRoom, &ui::MakesRoom::startAgain, &app,
                     [&instance]
                     {
                         instance.release();
                         QProcess::startDetached(QApplication::applicationFilePath(), QApplication::arguments().mid(1));
                         QApplication::quit();
                     });
    ui::QuitSignals quitSignals; // a kill lets go of the keyboard and mouse first
    QObject::connect(&quitSignals, &ui::QuitSignals::quitRequested, &app, &QApplication::quit);
    agentClient.start();
    software->start();
    window.desk()->settings()->start();
    desk.start();
    restarts.start();
    messages.start();

    const bool inTray = tray.showWhenAvailable();
    if (!inTray || p.isSet("show"))
    {
        window.show(); // no tray yet (logon) or at all (some Linux desktops): the window
    }

    return app.exec();
}
