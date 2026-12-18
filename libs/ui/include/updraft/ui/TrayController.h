#pragma once
#include "updraft/client/AgentClient.h"
#include "updraft/ui/Export.h"

#include <QMenu>
#include <QObject>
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
    explicit TrayController(client::AgentClient *agent, QObject *parent = nullptr);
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

    client::AgentClient *m_agent;
    QSystemTrayIcon m_tray;
    QMenu m_menu;
    QAction *m_status, *m_time, *m_pause;
    QTimer m_tick;   // elapsed time / time left keep moving between progress events
};

} // namespace updraft::ui
