#pragma once
#include "updraft/fleet_ui/ConsoleDesk.h"
#include "updraft/fleet_ui/ScriptEditorDesk.h"

#include <QQuickWindow>

#include <memory>

namespace updraft::fleet_ui {

// The Qt Quick window of the script editor (qml/EditorMain.qml): takes the place of ScriptEditorWindow. Made when a script
// is first wanted, and kept: closing hides it.
class UPDRAFT_FLEET_UI_EXPORT EditorWindow : public QObject {
    Q_OBJECT
public:
    explicit EditorWindow(ConsoleDesk *console, QObject *parent = nullptr);
    ~EditorWindow() override;
    ScriptEditorDesk *desk();                           // makes the window
    QQuickWindow *window();
    bool made() const { return bool(m_desk); }

private:
    void make();
    void show();
    ConsoleDesk *m_console;
    std::unique_ptr<ScriptEditorDesk> m_desk;           // before the window, which reads it
    std::unique_ptr<QQuickWindow> m_window;
};

} // namespace updraft::fleet_ui
