#include "updraft/ui_style/TraySink.h"

namespace updraft::ui_style
{

TraySink::TraySink(QSystemTrayIcon* tray, QObject* parent)
    : notify::NotificationSink(parent),
      m_tray(tray)
{
    // The tray reports only "a message was clicked"; the last one shown is the one that was.
    const auto onMessageClicked = [this]
    {
        emit clicked(m_lastAction);
    };

    connect(m_tray, &QSystemTrayIcon::messageClicked, this, onMessageClicked);
}

void TraySink::show(const notify::Notification& n)
{
    if (!m_tray->isVisible())
    {
        return;
    }

    m_lastAction = n.action;

    const auto icon = n.severity == notify::Severity::Critical  ? QSystemTrayIcon::Critical
                      : n.severity == notify::Severity::Warning ? QSystemTrayIcon::Warning
                                                                : QSystemTrayIcon::Information;

    m_tray->showMessage(n.title, n.body, icon);
}

} // namespace updraft::ui_style
