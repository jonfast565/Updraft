#include "updraft/ui/AgentWindow.h"

#include "updraft/quick_style/Engine.h"
#include "updraft/ui/DockPolicy.h"
#include "updraft/ui_style/Icons.h"

namespace updraft::ui
{

AgentWindow::AgentWindow(QtAgentClient* agent, notify::Notifier* notifier, QObject* parent)
    : QObject(parent),
      m_agent(agent),
      m_desk(agent, notifier),
      m_window(quick_style::Engine::shared().window("Updraft.Agent", "AgentMain",
                                                    { { QStringLiteral("desk"), QVariant::fromValue(&m_desk) } }))
{
    m_window->setIcon(ui_style::brandIcon());
    connect(m_window.get(), SIGNAL(quitAsked()), this, SIGNAL(quitRequested())); // declared in the QML
    connect(m_window.get(), &QWindow::visibleChanged, this,
            [this](bool on)
            {
                DockPolicy::windowVisible(on); // a Dock icon while the window is open (macOS)

                if (!on)
                {
                    emit closed();
                }
            });
    // someone who opens the window because an update is ready finds that one; in an open window nothing moves by itself
    connect(agent, &QtAgentClient::approvalNeeded, this,
            [this](const QJsonObject& r)
            {
                if (!m_window->isActive())
                {
                    m_desk.updates()->select(UpdatesModel::productKey(r.value(u"product").toString()));
                }
            });
}

void AgentWindow::show()
{
    if (m_desk.managed() && m_desk.software()->offered() && m_desk.place() == AgentDesk::Updates &&
        !m_window->isVisible())
    {
        m_desk.setPlace(AgentDesk::Software);
    }

    m_window->show();
    m_window->raise();
    m_window->requestActivate();
}

void AgentWindow::showNotifications()
{
    showPlace(AgentDesk::Computer);
}

void AgentWindow::showPlace(int place)
{
    m_desk.setPlace(place);
    show();
}

void AgentWindow::showProduct(const QString& name)
{
    m_desk.updates()->select(UpdatesModel::productKey(name));
    showPlace(AgentDesk::Updates);
}

} // namespace updraft::ui
