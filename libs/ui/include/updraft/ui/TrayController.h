// +--------------------------------------------------------------------------------------------------+
// | File:        TrayController.h                                                                    |
// | Description: Menu-bar / system-tray item.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/QtAgentClient.h"
#include "updraft/ui_style/NotificationCategory.h"
#include "updraft/ui_style/Notifier.h"
#include "updraft/ui_style/TraySink.h"

#include <QJsonObject>
#include <QMenu>
#include <QObject>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTimer>

class QPainter;

namespace updraft::ui
{

// `progress` in 0..1 draws a progress ring instead of the busy glyph while a job runs (< 0: no ring).
UPDRAFT_UI_EXPORT QIcon iconFor(client::TrayState s, bool monochrome, double progress = -1);

// Menu-bar / system-tray item. `trayAvailable` false (some Linux desktops) means the caller should show the main
// window instead; notifications then fall back to the window's banner.
class UPDRAFT_UI_EXPORT TrayController : public QObject
{
    Q_OBJECT
public:
    // `settings` keeps the notification preferences (default: the application's QSettings).
    explicit TrayController(QtAgentClient* agent, QSettings* settings = nullptr, QObject* parent = nullptr);
    static QList<notify::NotificationCategory> notificationCategories();

    notify::Notifier* notifier() { return &m_notifier; }

    static bool trayAvailable() { return QSystemTrayIcon::isSystemTrayAvailable(); }

    void show() { m_tray.show(); }

    // Shows the tray icon now, or once the desktop's tray appears: an app started at logon can run before the taskbar
    // (Windows first-logon commands, the Run key). true when it is shown now; the caller then needs no window fallback.
    bool showWhenAvailable();

    bool reachable() const
    {
        return m_tray.isVisible() || m_trayWait.isActive();
    } // the icon is there, or may still appear

    void insertUnderStatus(QAction* a);

    QAction* checkAction() const { return m_check; }

    QAction* pauseAction() const { return m_pause; }

    QSystemTrayIcon& tray() { return m_tray; }

    QMenu& menu() { return m_menu; }

    const QList<QAction*>& readyActions() const { return m_ready; }

    // The portal answers: `managed`, but the agent's own socket is an administrator's; `software`, there is something
    // to get.
    void setPortal(bool managed, bool software);
    void setChecking(bool on);           // through the portal; its own agent it asks itself
    void setRights(const QString& line); // "" = no time as administrator runs

    QAction* rightsAction() const { return m_rights; }

    void setHelp(bool offered) { m_help->setVisible(offered); }

    QAction* helpAction() const { return m_help; }

    QAction* softwareAction() const { return m_software; }

    QAction* statusAction() const { return m_status; }

    QAction* timeAction() const { return m_time; }

    QMenu* maintenanceMenu() const { return m_maintain; } // Change… and Repair, for each installed product

signals:
    void openWindowRequested();
    void productRequested(const QString& product);
    void historyRequested();
    void softwareRequested();
    void helpRequested();
    void checkRequested(); // through the portal
    void computerRequested();
    void settingsRequested();
    void notificationSettingsRequested();
    void quitRequested();

private:
    friend UPDRAFT_UI_EXPORT QIcon iconFor(client::TrayState s, bool monochrome, double progress);
    static void drawProgress(QPainter& painter, bool monochrome, double progress);
    static void drawGlyph(QPainter& painter, client::TrayState s);
    void update();
    void updateMaintenance();
    void updateReady();
    void change(const QString& dir, const QString& product);
    // The steps of the constructor, in the order of the menu.
    void addStatus();
    void addSoftware();
    void addUpdates();
    void addPages();
    void connectAgent();
    void connectNotifications();

    static QString nameOf(const QJsonObject& release); // "Acme App 2.1.0"
    void onSessionNotice(const QString& kind, const QString& text);
    void onApprovalNeeded(const QJsonObject& release);
    void onUpdateReady(const QJsonObject& release);
    void onJobFinished(const QJsonObject& job);
    void onConnectionChanged(bool isConnected);
    void announce(const QString& category, const QString& key, const QString& title, const QString& body,
                  notify::Severity sev);

    QtAgentClient* m_agent;
    QSettings m_ownSettings;
    QSystemTrayIcon m_tray;
    ui_style::TraySink m_sink;
    notify::Notifier m_notifier;
    QMenu m_menu;
    QAction* m_status;
    QAction* m_time;
    QAction* m_pause;
    QAction* m_check;
    QAction* m_software;
    QAction* m_help;
    QAction* m_rights;
    bool m_managed = false;
    bool m_isChecking = false;
    QMenu* m_maintain;
    QAction* m_readyEnd; // those above it are one for each update that is ready
    QList<QAction*> m_ready;
    static constexpr int kReady = 5;
    int m_wasConnected = -1; // -1 not yet known; connection events only on a change after the first answer
    QTimer m_tick;           // elapsed time / time left keep moving between progress events
    QTimer m_trayWait;
    int m_trayChecks = 0;
    static constexpr int kTrayCheckMs = 2000;
    static constexpr int kTrayChecks = 150; // five minutes
};

} // namespace updraft::ui
