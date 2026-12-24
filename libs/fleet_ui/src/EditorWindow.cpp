#include "updraft/fleet_ui/EditorWindow.h"
#include "updraft/quick_style/Engine.h"
#include "updraft/ui_style/Icons.h"

namespace updraft::fleet_ui {

EditorWindow::EditorWindow(ConsoleDesk *console, QObject *parent) : QObject(parent), m_console(console)
{
    m_console->core()->scriptDesk()->setSeat([this](bool make) { return make ? desk() : m_desk.get(); });
    connect(m_console->core()->session(), &SessionController::forgotten, this, [this] { if (m_desk) m_desk->forget(); });
}

EditorWindow::~EditorWindow() { m_console->core()->scriptDesk()->setSeat({}); }

ScriptEditorDesk *EditorWindow::desk()
{
    make();
    return m_desk.get();
}

QQuickWindow *EditorWindow::window()
{
    make();
    return m_window.get();
}

void EditorWindow::make()
{
    if (m_desk) return;
    m_desk = std::make_unique<ScriptEditorDesk>(m_console->core(), m_console->core()->scriptDesk()->draftsDir());
    m_window = quick_style::Engine::shared().window("Updraft.Fleet", "EditorMain", {{QStringLiteral("desk"), QVariant::fromValue(m_desk.get())}, {QStringLiteral("fleet"), QVariant::fromValue(m_console)}});
    m_window->setIcon(ui_style::fleetIcon());
    connect(m_desk.get(), &ScriptEditorDesk::shown, this, &EditorWindow::show);
    // the console's questions are asked in the window that is used
    connect(m_window.get(), &QWindow::activeChanged, this, [this] { if (m_window->isActive()) m_console->setInEditor(true); });
    connect(m_window.get(), &QWindow::visibleChanged, this, [this](bool on) { if (!on) m_console->setInEditor(false); });
}

void EditorWindow::show()
{
    m_window->show();
    m_window->raise();
    m_window->requestActivate();
    m_console->setInEditor(true);
}

} // namespace updraft::fleet_ui
