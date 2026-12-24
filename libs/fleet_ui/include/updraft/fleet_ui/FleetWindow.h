#pragma once
#include "updraft/fleet_ui/ConsoleDesk.h"
#include "updraft/ide_ui/IdeWindow.h"

#include <QQuickWindow>

#include <memory>

namespace updraft::fleet_ui {

// The console's window (qml/FleetMain.qml) on a ConsoleCore. The core's dialogs open in front of it.
class UPDRAFT_FLEET_UI_EXPORT FleetWindow : public QObject {
    Q_OBJECT
public:
    explicit FleetWindow(ConsoleCore *core, QObject *parent = nullptr);
    ~FleetWindow() override;
    ConsoleDesk *desk() { return &m_desk; }
    QQuickWindow *window() const { return m_window.get(); }
    void show();                                      // and in front of the others
    ide_ui::IdeWindow *openIde();                     // a window of its own; made when first needed
    void setIdeSettings(QSettings *settings) { m_ideSettings = settings; }   // before it is first opened; outlives this window
    void handleAction(const QString &action);
    void saveView(QSettings &to) const;
    void restoreView(const QSettings &from);

signals:
    void quitRequested();

private:
    ConsoleDesk m_desk;                               // before the window, which reads it
    std::unique_ptr<QQuickWindow> m_window;
    QSettings *m_ideSettings = nullptr;
    std::unique_ptr<ide_ui::IdeWindow> m_ide;
};

} // namespace updraft::fleet_ui
