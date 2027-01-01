#include "updraft/fleet_ui/FleetWindow.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/quick_style/Engine.h"
#include "updraft/quick_style/WindowPlace.h"
#include "updraft/ui_style/Icons.h"

namespace updraft::fleet_ui
{

FleetWindow::FleetWindow(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_desk(core),
      m_window(quick_style::Engine::shared().window("Updraft.Fleet", "FleetMain",
                                                    { { QStringLiteral("desk"), QVariant::fromValue(&m_desk) } })),
      m_results(core->client(), core->resultsDesk()),
      m_editor(&m_desk)
{
    m_window->setIcon(ui_style::fleetIcon());
    core->session()->setBusy(&quick_style::Engine::asking);
    connect(&m_desk, &ConsoleDesk::windowWanted, this, &FleetWindow::show);
    connect(&m_desk, &ConsoleDesk::ideWanted, this, &FleetWindow::openIde);
    connect(core->session(), &SessionController::forgotten, &m_results, &ResultsWindows::closeAll);

    const auto onActiveChanged = [this]
    {
        if (m_window->isActive())
        {
            m_desk.setInEditor(false);
        }
    };

    connect(m_window.get(), &QWindow::activeChanged, this, onActiveChanged);

    const auto onAsked = [this]
    {
        if (m_desk.inEditor())
        {
            show();
        }
    };

    connect(m_desk.plan(), &PlanForm::asked, this,
            onAsked); // a script to be staged: the plan is made here

    const auto onSend = [this]
    {
        if (!m_window->isActive())
        {
            show();
        }
    };

    connect(m_desk.sending(), &SendDesk::asked, this, onSend); // the window of a machine's files asks for it too
    connect(m_window.get(), SIGNAL(quitAsked()), this, SIGNAL(quitRequested())); // declared in the QML
}

ide_ui::IdeWindow* FleetWindow::openIde()
{
    if (!m_ide)
    {
        m_ide = std::make_unique<ide_ui::IdeWindow>(m_settings);
    }

    m_ide->show();
    return m_ide.get();
}

FleetWindow::~FleetWindow()
{
    m_window->disconnect(this);
} // going, it still says that it is no longer active

void FleetWindow::show()
{
    quick_style::WindowPlace::bring(*m_window);
}

void FleetWindow::keepIn(QSettings* settings)
{
    m_settings = settings;
    m_results.keepIn(settings);
    m_editor.keepIn(settings);
    m_desk.sessions()->keepIn(settings);
}

void FleetWindow::handleAction(const QString& action)
{
    m_desk.handleAction(action);

    if (!action.startsWith(u"results:"))
    {
        show();
    }
}

void FleetWindow::saveView(QSettings& to) const
{
    quick_style::WindowPlace::save(to, "console/window", *m_window);
    m_desk.saveView(to);
}

void FleetWindow::restoreView(const QSettings& from)
{
    quick_style::WindowPlace::restore(from, "console/window", *m_window);
    m_desk.restoreView(from);
}

} // namespace updraft::fleet_ui
