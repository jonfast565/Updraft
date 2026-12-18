#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QAction>
#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>

namespace updraft::fleet_ui {

// The console's tray / menu-bar item. Its icon says connected, needs attention or disconnected, and the count is in the
// tooltip and the menu as words, so state never rides on colour alone.
class UPDRAFT_FLEET_UI_EXPORT FleetTray : public QObject {
    Q_OBJECT
public:
    enum class State { NotConnected, Disconnected, Healthy, Attention };

    explicit FleetTray(QObject *parent = nullptr);
    static bool available() { return QSystemTrayIcon::isSystemTrayAvailable(); }
    static State stateFor(bool configured, bool connected, int attention);
    static QString tooltipFor(State s, int attention);
    static QIcon iconFor(State s, bool monochrome);

    void show() { m_tray.show(); }
    void setStatus(bool configured, bool connected, int attention);
    State state() const { return m_state; }
    QSystemTrayIcon *tray() { return &m_tray; }
    QMenu *menu() { return &m_menu; }
    QAction *attentionAction() const { return m_attention; }
    QAction *muteAction() const { return m_mute; }

signals:
    void openRequested();
    void attentionRequested();
    void refreshRequested();
    void muteToggled(bool muted);
    void quitRequested();

private:
    QSystemTrayIcon m_tray;
    QMenu m_menu;
    QAction *m_attention, *m_mute;
    State m_state = State::NotConnected;
};

} // namespace updraft::fleet_ui
