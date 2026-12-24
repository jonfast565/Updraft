#pragma once
#include "updraft/quick_style/Engine.h"
#include "updraft/ui/AgentDesk.h"
#include "updraft/ui/Export.h"

#include <QQuickWindow>

#include <memory>

namespace updraft::ui {

// The agent's window (qml/AgentMain.qml) on an AgentDesk. Closing it only hides it: the app stays in the tray.
class UPDRAFT_UI_EXPORT AgentWindow : public QObject {
    Q_OBJECT
public:
    AgentWindow(QtAgentClient *agent, notify::Notifier *notifier, QObject *parent = nullptr);
    AgentDesk *desk() { return &m_desk; }
    QQuickWindow *window() const { return m_window.get(); }
    void show();                        // and in front of the others
    void showNotifications();

signals:
    void closed();
    void quitRequested();

private:
    QtAgentClient *m_agent;
    AgentDesk m_desk;                   // before the window, which reads it
    quick_style::Engine m_engine;
    std::unique_ptr<QQuickWindow> m_window;
};

} // namespace updraft::ui
