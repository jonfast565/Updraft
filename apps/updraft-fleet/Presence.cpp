#include "Presence.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/FleetEvents.h"
#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/Notifier.h"
#include "updraft/ui_style/OpenedAgain.h"

#include <QApplication>
#include <QSettings>

using namespace updraft;

Presence::Presence(QSettings* settings)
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

    const auto onChanged = [this]
    {
        m_tray.muteAction()->setChecked(m_notifier.muted());
    };

    QObject::connect(&m_notifier, &notify::Notifier::changed, &m_tray, onChanged);
    QObject::connect(&m_tray, &fleet_ui::FleetTray::muteToggled, &m_notifier, &notify::Notifier::setMuted);
    QObject::connect(&m_tray, &fleet_ui::FleetTray::quitRequested, qApp, &QApplication::quit);

    if (tray)
    {
        m_tray.show();
    }
}

void Presence::serve(fleet_ui::ConsoleCore* core, fleet_ui::FleetWindow* window)
{
    const auto onNotificationRaised = [this](const notify::Notification& n)
    {
        m_notifier.notify(n);
    };

    QObject::connect(core, &fleet_ui::ConsoleCore::notificationRaised, &m_notifier, onNotificationRaised);
    QObject::connect(&m_notifier, &notify::Notifier::clicked, window, &fleet_ui::FleetWindow::handleAction);

    auto configPath = [window](const QString& action)
    {
        window->handleAction(action);
    };

    m_tray.serve(core, std::move(configPath));

    const auto showWindow = [window]
    {
        window->show();
    };

    ui_style::OpenedAgain::tell(window, showWindow);
}
