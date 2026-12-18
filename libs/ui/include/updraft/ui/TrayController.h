#pragma once
#include "updraft/client/AgentClient.h"
#include "updraft/ui_style/Notifier.h"
#include "updraft/ui/Export.h"
#include "updraft/ui_style/TraySink.h"

#include <QMenu>
#include <QObject>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTimer>

namespace updraft::ui {

// `progress` in 0..1 draws a progress ring instead of the busy glyph while a job runs (< 0: no ring).
UPDRAFT_UI_EXPORT QIcon iconFor(client::TrayState s, bool monochrome, double progress = -1);

// Menu-bar / system-tray item. `trayAvailable` false (some Linux desktops) means the caller should show the main
// window instead; notifications then fall back to the window's banner.
class UPDRAFT_UI_EXPORT TrayController : public QObject {
    Q_OBJECT
public:
    // `settings` keeps the notification preferences (default: the application's QSettings).
    explicit TrayController(client::AgentClient *agent, QSettings *settings = nullptr, QObject *parent = nullptr);
    static QList<notify::NotificationCategory> notificationCategories();
    notify::Notifier *notifier() { return &m_notifier; }
    void showNotificationSettings();
    static bool trayAvailable() { return QSystemTrayIcon::isSystemTrayAvailable(); }
    void show() { m_tray.show(); }
    QSystemTrayIcon &tray() { return m_tray; }
    QMenu &menu() { return m_menu; }
    QAction *statusAction() const { return m_status; }
    QAction *timeAction() const { return m_time; }

signals:
    void openWindowRequested();
    void quitRequested();

private:
    void update();
    void connectNotifications();
    void announce(const QString &category, const QString &key, const QString &title, const QString &body, notify::Severity sev);

    client::AgentClient *m_agent;
    QSettings m_ownSettings;
    QSystemTrayIcon m_tray;
    ui_style::TraySink m_sink;
    notify::Notifier m_notifier;
    QMenu m_menu;
    QAction *m_status, *m_time, *m_pause;
    int m_wasConnected = -1;   // -1 not yet known; connection events only on a change after the first answer
    QTimer m_tick;   // elapsed time / time left keep moving between progress events
};

} // namespace updraft::ui
