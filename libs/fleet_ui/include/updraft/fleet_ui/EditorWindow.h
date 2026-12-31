// +--------------------------------------------------------------------------------------------------+
// | File:        EditorWindow.h                                                                      |
// | Description: The Qt Quick window of the script editor (qml/EditorMain.qml).                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/ConsoleDesk.h"
#include "updraft/fleet_ui/EditorTabs.h"
#include "updraft/fleet_ui/Export.h"

#include <QQuickWindow>

#include <memory>

namespace updraft::fleet_ui
{

// The Qt Quick window of the script editor (qml/EditorMain.qml). Made when a script
// is first wanted, and kept: closing hides it.
class UPDRAFT_FLEET_UI_EXPORT EditorWindow : public QObject
{
    Q_OBJECT
public:
    explicit EditorWindow(ConsoleDesk* console, QObject* parent = nullptr);
    ~EditorWindow() override;

    void keepIn(QSettings* settings) { m_settings = settings; } // where it was, before it is made; outlives this

    EditorTabs* tabs(); // makes the window

    ScriptEditorDesk* desk() { return tabs()->desk(); } // of the script in front

    QQuickWindow* window();

    bool made() const { return bool(m_tabs); }

private:
    void make();
    void show();
    ConsoleDesk* m_console;
    QSettings* m_settings = nullptr;
    std::unique_ptr<EditorTabs> m_tabs; // before the window, which reads it
    std::unique_ptr<QQuickWindow> m_window;
};

} // namespace updraft::fleet_ui
