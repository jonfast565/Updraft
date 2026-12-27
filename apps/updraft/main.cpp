// updraft — tray / menu-bar app and main window. Talks to a running updraftd; with --embedded-agent it hosts the
// agent engine in-process (single-user machines, development).
#include "AgentsErrand.h"
#include "EmbeddedAgent.h"
#include "EmbeddedErrand.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/agent/SettingChoices.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/CommandLine.h"
#include "updraft/io/QtReactor.h"
#include "updraft/quick_style/Graphics.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/ui/AgentWindow.h"
#include "updraft/ui/AppLife.h"
#include "updraft/ui/DeskController.h"
#include "updraft/ui/MakesRoom.h"
#include "updraft/ui/MessageController.h"
#include "updraft/ui/QuitSignals.h"
#include "updraft/ui/RestartController.h"
#include "updraft/ui/SingleInstance.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui/WindowPlatform.h"
#include "updraft/ui_style/Icons.h"
#ifdef __APPLE__
#include "updraft/desk_helper/HelperMain.h"
#endif

#include <QApplication>
#include <QCommandLineParser>
#include <QDateTime>
#include <QFileInfo>
#include <QMessageBox>
#include <QProcess>
#ifdef __APPLE__
#include <dlfcn.h>
#endif

using namespace updraft;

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
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions(
    {
        { "embedded-agent", "Run the update agent inside this process (user scope)" },
        { "config", "Agent configuration for --embedded-agent", "file" },
        { "socket", "Connect to this IPC socket instead of the default agents", "name" },
        { "show", "Open the main window at startup" }
    });
    parser.process(app);
    ui::SingleInstance instance;

    if (!parser.isSet("socket") && !parser.isSet("embedded-agent") && !instance.claim())
    {
        return 0; // the running one shows itself
    }

    io::QtReactor reactor; // the embedded agent's loop (before it, so it goes last)
    std::unique_ptr<EmbeddedAgent> embedded;
    QStringList candidates =
        parser.isSet("socket")
            ? QStringList{ parser.value("socket") }
            : QStringList
            {
                QString::fromStdString(base::AppPaths::ipcSocketName(base::AppPaths::Scope::System)),
                QString::fromStdString(base::AppPaths::ipcSocketName(base::AppPaths::Scope::User))
            };

    if (parser.isSet("embedded-agent"))
    {
        embedded = std::make_unique<EmbeddedAgent>(reactor, parser.value("config").toStdString());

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
    const auto onChanged = [&tray, &window]
    {
        tray.setPortal(window.desk()->managed(), window.desk()->software()->offered());
    };

    QObject::connect(window.desk(), &ui::AgentDesk::changed, &tray, onChanged);
    const auto onSoftwareRequested = [&window]
    {
        window.showPlace(ui::AgentDesk::Software);
    };

    QObject::connect(&tray, &ui::TrayController::softwareRequested, &window, onSoftwareRequested);
    const auto goOn = [&tray, &window]
    {
        tray.setHelp(window.desk()->help()->offered());
    };

    QObject::connect(window.desk()->help(), &ui::HelpDesk::changed, &tray, goOn);
    const auto showRights = [&tray, &window]
    {
        const ui::RightsDesk* rights = window.desk()->rights();
        tray.setRights(rights->running() ? rights->line() : QString());
    };

    QObject::connect(window.desk()->rights(), &ui::RightsDesk::changed, &tray, showRights);
    const auto onHelpRequested = [&window]
    {
        window.showPlace(ui::AgentDesk::Computer);
        window.desk()->help()->begin();
    };

    QObject::connect(&tray, &ui::TrayController::helpRequested, &window, onHelpRequested);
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
    const auto onHistoryRequested = [&window]
    {
        window.showPlace(ui::AgentDesk::History);
    };

    QObject::connect(&tray, &ui::TrayController::historyRequested, &window, onHistoryRequested);
    const auto onComputerRequested = [&window]
    {
        window.showPlace(ui::AgentDesk::Computer);
    };

    QObject::connect(&tray, &ui::TrayController::computerRequested, &window, onComputerRequested);
    const auto onSettingsRequested = [&window]
    {
        window.showPlace(ui::AgentDesk::Settings);
    };

    QObject::connect(&tray, &ui::TrayController::settingsRequested, &window, onSettingsRequested);
    QObject::connect(&instance, &ui::SingleInstance::showRequested, &window, &ui::AgentWindow::show);
    QObject::connect(&tray, &ui::TrayController::quitRequested, &app, &QApplication::quit);
    QObject::connect(&tray, &ui::TrayController::notificationSettingsRequested, &window,
                     &ui::AgentWindow::showNotifications);
    QObject::connect(&window, &ui::AgentWindow::quitRequested, &app, &QApplication::quit);
    const auto isReachable = [&tray]
    {
        return tray.reachable();
    };

    const auto isNeeded = [&desk, &embedded]
    {
        return desk.running() || (embedded && embedded->busy());
    };

    ui::AppLife life({ isReachable, isNeeded });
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
    const auto onStartAgain = [&instance]
    {
        instance.release();
        QProcess::startDetached(QApplication::applicationFilePath(), QApplication::arguments().mid(1));
        QApplication::quit();
    };

    QObject::connect(&makesRoom, &ui::MakesRoom::startAgain, &app, onStartAgain);
    ui::QuitSignals quitSignals; // a kill lets go of the keyboard and mouse first
    QObject::connect(&quitSignals, &ui::QuitSignals::quitRequested, &app, &QApplication::quit);
    agentClient.start();
    software->start();
    window.desk()->settings()->start();
    desk.start();
    restarts.start();
    messages.start();

    const bool inTray = tray.showWhenAvailable();
    if (!inTray || parser.isSet("show"))
    {
        window.show(); // no tray yet (logon) or at all (some Linux desktops): the window
    }

    return app.exec();
}
