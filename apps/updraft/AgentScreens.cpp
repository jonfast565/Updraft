#include "AgentScreens.h"

#include "updraft/quick_style/Theme.h"
#include "updraft/ui_style/OpenedAgain.h"

#include <QDateTime>
#include <QFileInfo>
#include <QProcess>

using namespace updraft;

AgentScreens::AgentScreens(QApplication& app, ui::SingleInstance& instance, const QStringList& agents,
                           EmbeddedAgent* embedded)
    : m_app(app),
      m_instance(instance),
      m_embedded(embedded),
      m_client(agents),
      m_tray(&m_client),
      m_window(&m_client, m_tray.notifier()),
      m_desk(agents, m_tray.notifier(), ui::DeskController::Options()),
      m_restarts(agents, m_tray.notifier()),
      m_messages(agents, m_tray.notifier()),
      m_life(
      {
          [this]
          {
              return m_tray.reachable();
          },
          [this]
          {
              return isNeeded();
          }
      }),
      m_makesRoom(&m_client, room())
{
    m_window.desk()->software()->keepIn(quick_style::Theme::sharedSettings());
    m_tray.insertUnderStatus(m_restarts.menuAction());
    m_tray.insertUnderStatus(m_messages.menuAction());

    const auto showWindow = [this]
    {
        m_window.show();
    };

    QObject::connect(m_window.desk()->keepUpdated(), &ui::KeepUpdatedDesk::asksNow, &m_window, showWindow);
    showInTray();
    openFromTray();
    quitWithApp();
}

void AgentScreens::start(bool showWindow)
{
    m_client.start();
    m_window.desk()->software()->start();
    m_window.desk()->settings()->start();
    m_window.desk()->keepUpdated()->start(quick_style::Theme::sharedSettings());
    m_desk.start();
    m_restarts.start();
    m_messages.start();

    const bool inTray = m_tray.showWhenAvailable();
    if (!inTray || showWindow)
    {
        m_window.show(); // no tray yet (logon) or at all (some Linux desktops): the window
    }
}

// What the window knows and the tray's menu shows, too
void AgentScreens::showInTray()
{
    const auto showPortal = [this]
    {
        m_tray.setPortal(m_window.desk()->managed(), m_window.desk()->software()->offered());
        m_tray.setChecking(m_window.desk()->checking());
    };

    QObject::connect(m_window.desk(), &ui::AgentDesk::changed, &m_tray, showPortal);

    const auto showHelp = [this]
    {
        m_tray.setHelp(m_window.desk()->help()->offered());
    };

    QObject::connect(m_window.desk()->help(), &ui::HelpDesk::changed, &m_tray, showHelp);

    const auto showRights = [this]
    {
        const ui::RightsDesk* rights = m_window.desk()->rights();

        m_tray.setRights(rights->running() ? rights->line() : QString());
    };

    QObject::connect(m_window.desk()->rights(), &ui::RightsDesk::changed, &m_tray, showRights);
}

void AgentScreens::openFromTray()
{
    open(&ui::TrayController::softwareRequested, ui::AgentDesk::Software);
    open(&ui::TrayController::historyRequested, ui::AgentDesk::History);
    open(&ui::TrayController::computerRequested, ui::AgentDesk::Computer);
    open(&ui::TrayController::settingsRequested, ui::AgentDesk::Settings);

    const auto beginHelp = [this]
    {
        m_window.showPlace(ui::AgentDesk::Computer);
        m_window.desk()->help()->begin();
    };

    QObject::connect(&m_tray, &ui::TrayController::helpRequested, &m_window, beginHelp);
    QObject::connect(&m_tray, &ui::TrayController::checkRequested, m_window.desk()->software(),
                     &ui::SoftwareDesk::check);
    QObject::connect(&m_tray, &ui::TrayController::openWindowRequested, &m_window, &ui::AgentWindow::show);
    QObject::connect(&m_tray, &ui::TrayController::productRequested, &m_window, &ui::AgentWindow::showProduct);
    QObject::connect(&m_tray, &ui::TrayController::notificationSettingsRequested, &m_window,
                     &ui::AgentWindow::showNotifications);
    QObject::connect(&m_instance, &ui::SingleInstance::showRequested, &m_window, &ui::AgentWindow::show);

    const auto showWindow = [this]
    {
        m_window.show();
    };

    ui_style::OpenedAgain::tell(&m_window, showWindow);
}

void AgentScreens::open(void (ui::TrayController::*request)(), ui::AgentDesk::Place place)
{
    const auto show = [this, place]
    {
        m_window.showPlace(place);
    };

    QObject::connect(&m_tray, request, &m_window, show);
}

void AgentScreens::quitWithApp()
{
    QObject::connect(&m_tray, &ui::TrayController::quitRequested, &m_app, &QApplication::quit);
    QObject::connect(&m_window, &ui::AgentWindow::quitRequested, &m_app, &QApplication::quit);
    QObject::connect(&m_window, &ui::AgentWindow::closed, &m_life, &ui::AppLife::check);
    QObject::connect(&m_life, &ui::AppLife::quit, &m_app, &QApplication::quit);
    QObject::connect(&m_makesRoom, &ui::MakesRoom::quit, &m_app, &QApplication::quit);

    const auto onStartAgain = [this]
    {
        startAgain();
    };

    QObject::connect(&m_makesRoom, &ui::MakesRoom::startAgain, &m_app, onStartAgain);
    QObject::connect(&m_quitSignals, &ui::QuitSignals::quitRequested, &m_app, &QApplication::quit);
}

void AgentScreens::startAgain()
{
    m_instance.release();
    QProcess::startDetached(QApplication::applicationFilePath(), QApplication::arguments().mid(1));
    QApplication::quit();
}

// Somebody looks at this screen, or the agent inside this process is at work.
bool AgentScreens::isNeeded() const
{
    return m_desk.running() || (m_embedded && m_embedded->busy());
}

ui::MakesRoom::Facts AgentScreens::room() const
{
    ui::MakesRoom::Facts facts
    {
        QApplication::applicationFilePath(),
        [this]
        {
            return isNeeded();
        },
        {}
    };

#ifdef _WIN32
    const QDateTime made = QFileInfo(facts.program).lastModified();

    facts.replaced = [made, program = facts.program]
    {
        const QFileInfo now(program);

        return now.exists() && now.lastModified() != made;
    };
#endif

    return facts;
}
