#include "updraft/fleet_ui/SessionWindows.h"
#include "updraft/fleet_ui/DesktopDesk.h"
#include "updraft/fleet_ui/ManageDesk.h"
#include "updraft/fleet_ui/TerminalDesk.h"
#include "updraft/quick_style/Engine.h"
#include "updraft/quick_style/WindowPlace.h"
#include "updraft/ui_style/Icons.h"

namespace updraft::fleet_ui
{

using fleet::CommandAction;

SessionWindows::SessionWindows(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core)
{}

SessionWindows::~SessionWindows()
{
    for (auto& [which, o] : m_open)
    {
        o.window->disconnect(this);
    }
}

SessionWindows::Open SessionWindows::make(CommandAction kind, const QString& machine, const QString& name)
{
    Open o;
    const char *file = nullptr, *place = nullptr;
    QVariant desk;
    const auto use = [&]<class Desk>(std::unique_ptr<Desk> d, const char* itsFile, const char* itsPlace)
    {
        desk = QVariant::fromValue(d.get());
        o.desk = std::move(d);
        file = itsFile;
        place = itsPlace;
    };

    if (kind == CommandAction::Terminal)
    {
        use(std::make_unique<TerminalDesk>(m_core, machine, name, m_settings), "TerminalMain", "windows/terminal");
    }
    else if (kind == CommandAction::Manage)
    {
        use(std::make_unique<ManageDesk>(m_core, machine, name, m_settings), "ManageMain", "windows/manage");
    }
    else
    {
        use(std::make_unique<DesktopDesk>(m_core, machine, name, m_settings), "DesktopMain", "windows/desktop");
    }

    o.window = quick_style::Engine::shared().window("Updraft.Fleet", file, { { QStringLiteral("desk"), desk } });
    o.window->setIcon(ui_style::fleetIcon());
    quick_style::WindowPlace::keep(m_places, place, *o.window);
    connect(o.window.get(), &QWindow::activeChanged, o.desk.get(),
            [w = o.window.get(), d = o.desk.get()]
            {
                if (w->isActive())
                {
                    d->lookedAt();
                }
            });
    return o;
}

void SessionWindows::open(CommandAction kind, const QString& machine, const QString& name)
{
    const Which which{ kind, machine };
    auto it = m_open.find(which);

    if (it == m_open.end())
    {
        it = m_open.emplace(which, make(kind, machine, name)).first;
        // Closed is gone, and the session with it. Not at once: its own code is still running.
        connect(it->second.window.get(), &QWindow::visibleChanged, this,
                [this, which](bool shown)
                {
                    if (!shown)
                    {
                        QMetaObject::invokeMethod(
                            this,
                            [this, which]
                            {
                                m_open.erase(which);
                            },
                            Qt::QueuedConnection);
                    }
                });
    }

    quick_style::WindowPlace::bring(*it->second.window);
}

ApproveDesk* SessionWindows::approving() const
{
    for (const auto& [which, o] : m_open)
    {
        if (o.desk->approvesHere())
        {
            return o.desk->approving();
        }
    }

    return nullptr;
}

QQuickWindow* SessionWindows::window(CommandAction kind, const QString& machine) const
{
    const auto it = m_open.find({ kind, machine });
    return it == m_open.end() ? nullptr : it->second.window.get();
}

SessionDesk* SessionWindows::desk(CommandAction kind, const QString& machine) const
{
    const auto it = m_open.find({ kind, machine });
    return it == m_open.end() ? nullptr : it->second.desk.get();
}

} // namespace updraft::fleet_ui
