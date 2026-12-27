// +--------------------------------------------------------------------------------------------------+
// | File:        FleetTray.h                                                                         |
// | Description: The console's tray / menu-bar item.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QAction>
#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>

#include <functional>

namespace updraft::fleet_ui
{

class ConsoleCore;

// The console's tray / menu-bar item. Its icon says connected, needs attention or disconnected, and the count is in the
// tooltip and the menu as words, so state never rides on colour alone.
class UPDRAFT_FLEET_UI_EXPORT FleetTray : public QObject
{
    Q_OBJECT
public:
    enum class State
    {
        NotConnected,
        Disconnected,
        Healthy,
        Attention
    };

    explicit FleetTray(QObject* parent = nullptr);

    static bool available() { return QSystemTrayIcon::isSystemTrayAvailable(); }

    static State stateFor(bool configured, bool connected, int attention);
    static QString tooltipFor(State s, int attention);
    static QIcon iconFor(State s, bool monochrome);

    void show() { m_tray.show(); }

    // What the menu does. `go` brings the window up and takes it there ("open", "page:machines", "attention").
    void serve(ConsoleCore* core, std::function<void(const QString&)> go);
    void setStatus(bool configured, bool connected, int attention);

    State state() const { return m_state; }

    QSystemTrayIcon* tray() { return &m_tray; }

    QMenu* menu() { return &m_menu; }

    QAction* attentionAction() const { return m_attention; }

    QAction* signInAction() const { return m_signIn; }

    QAction* sendAction() const { return m_send; }

    QAction* muteAction() const { return m_mute; }

signals:
    void openRequested();
    void attentionRequested();
    void pageRequested(const QString& action); // "page:machines"
    void signInRequested();
    void sendRequested();
    void refreshRequested();
    void muteToggled(bool muted);
    void quitRequested();

private:
    QSystemTrayIcon m_tray;
    QMenu m_menu;
    QAction* m_status;
    QAction* m_signIn;
    QAction* m_attention;
    QAction* m_send;
    QAction* m_refresh;
    QAction* m_mute;
    State m_state = State::NotConnected;
};

} // namespace updraft::fleet_ui
