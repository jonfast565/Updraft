#include "updraft/fleet_ui/FleetWindow.h"

#include "updraft/quick_style/Engine.h"
#include "updraft/ui_style/Icons.h"

#include <QGuiApplication>
#include <QScreen>

namespace updraft::fleet_ui {

FleetWindow::FleetWindow(ConsoleCore *core, QObject *parent)
    : QObject(parent), m_desk(core), m_window(quick_style::Engine::shared().window("Updraft.Fleet", "FleetMain", {{QStringLiteral("desk"), QVariant::fromValue(&m_desk)}}))
{
    m_window->setIcon(ui_style::fleetIcon());
    core->host()->setWindow(m_window.get());
    connect(&m_desk, &ConsoleDesk::ideWanted, this, &FleetWindow::openIde);
    connect(m_window.get(), SIGNAL(quitAsked()), this, SIGNAL(quitRequested()));   // declared in the QML
}

ide_ui::IdeWindow *FleetWindow::openIde()
{
    if (!m_ide) m_ide = std::make_unique<ide_ui::IdeWindow>(m_ideSettings);
    m_ide->show();
    return m_ide.get();
}

FleetWindow::~FleetWindow() = default;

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
