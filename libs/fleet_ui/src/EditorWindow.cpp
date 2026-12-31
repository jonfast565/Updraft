#include "updraft/fleet_ui/EditorWindow.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/quick_style/Engine.h"
#include "updraft/quick_style/WindowPlace.h"
#include "updraft/ui_style/Icons.h"

namespace updraft::fleet_ui
{

EditorWindow::EditorWindow(ConsoleDesk* console, QObject* parent)
    : QObject(parent),
      m_console(console)
{
    const auto editor = [this]
    {
        return tabs();
    };

    m_console->core()->scriptDesk()->setEditor(editor);

    const auto onForgotten = [this]
    {
        if (m_tabs)
        {
            m_tabs->forget();
        }
    };

    connect(m_console->core()->session(), &SessionController::forgotten, this, onForgotten);
}

EditorWindow::~EditorWindow()
{
    if (m_window)
    {
        m_window->disconnect(this); // going, it still says that it is no longer active
    }

    m_console->core()->scriptDesk()->setEditor({});
}

EditorTabs* EditorWindow::tabs()
{
    make();
    return m_tabs.get();
}

QQuickWindow* EditorWindow::window()
{
    make();
    return m_window.get();
}

void EditorWindow::make()
{
    if (m_tabs)
    {
        return;
    }

    m_tabs = std::make_unique<EditorTabs>(m_console->core(), m_console->core()->scriptDesk()->draftsDir());
    m_window = quick_style::Engine::shared().window("Updraft.Fleet", "EditorMain",
                                                    {
                                                        { QStringLiteral("docs"), QVariant::fromValue(m_tabs.get()) },
                                                        { QStringLiteral("fleet"), QVariant::fromValue(m_console) }
                                                    });
    m_window->setIcon(ui_style::fleetIcon());
    quick_style::WindowPlace::keep(m_settings, "windows/editor", *m_window);
    m_tabs->recover();
    connect(m_tabs.get(), &EditorTabs::shown, this, &EditorWindow::show);

    // the console's questions are asked in the window that is used
    const auto onActiveChanged = [this]
    {
        if (m_window->isActive())
        {
            m_console->setInEditor(true);
        }
    };

    connect(m_window.get(), &QWindow::activeChanged, this, onActiveChanged);

    const auto onVisibleChanged = [this](bool on)
    {
        if (!on)
        {
            m_console->setInEditor(false);
        }
    };

    connect(m_window.get(), &QWindow::visibleChanged, this, onVisibleChanged);
}

void EditorWindow::show()
{
    quick_style::WindowPlace::bring(*m_window);
    m_console->setInEditor(true);
}

} // namespace updraft::fleet_ui
