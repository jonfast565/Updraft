#include "updraft/fleet_ui/FleetWindow.h"

#include "updraft/quick_style/Engine.h"
#include "updraft/ui_style/Icons.h"

#include <QGuiApplication>
#include <QScreen>

namespace updraft::fleet_ui {

FleetWindow::FleetWindow(ConsoleCore *core, QObject *parent)
    : QObject(parent), m_desk(core), m_window(quick_style::Engine::shared().window("Updraft.Fleet", "FleetMain", {{QStringLiteral("desk"), QVariant::fromValue(&m_desk)}})),
      m_results(core->client(), core->resultsDesk()), m_editor(&m_desk)
{
    m_window->setIcon(ui_style::fleetIcon());
    core->session()->setBusy(&quick_style::Engine::asking);
    connect(&m_desk, &ConsoleDesk::ideWanted, this, &FleetWindow::openIde);
    connect(core->session(), &SessionController::forgotten, &m_results, &ResultsWindows::closeAll);
    connect(m_window.get(), &QWindow::activeChanged, this, [this] { if (m_window->isActive()) m_desk.setInEditor(false); });
    connect(m_desk.plan(), &PlanForm::asked, this, [this] { if (m_desk.inEditor()) show(); });   // a script to be staged: the plan is made here
    connect(m_window.get(), SIGNAL(quitAsked()), this, SIGNAL(quitRequested()));   // declared in the QML
}

ide_ui::IdeWindow *FleetWindow::openIde()
{
    if (!m_ide) m_ide = std::make_unique<ide_ui::IdeWindow>(m_ideSettings);
    m_ide->show();
    return m_ide.get();
}

FleetWindow::~FleetWindow() { m_window->disconnect(this); }   // going, it still says that it is no longer active

void FleetWindow::show()
{
    m_window->show();
    m_window->raise();
    m_window->requestActivate();
}

void FleetWindow::handleAction(const QString &action)
{
    m_desk.handleAction(action);
    if (!action.startsWith(u"results:")) show();
}

void FleetWindow::saveView(QSettings &to) const
{
    if (m_window->visibility() == QWindow::Windowed) to.setValue("console/window", m_window->geometry());
    m_desk.saveView(to);
}

void FleetWindow::restoreView(const QSettings &from)
{
    const QRect was = from.value("console/window").toRect();
    if (was.isValid() && QGuiApplication::screenAt(was.center())) m_window->setGeometry(was);   // a screen that is gone takes no window along
    m_desk.restoreView(from);
}

} // namespace updraft::fleet_ui
