#include "updraft/session_ui/SessionWindows.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/quick_style/Engine.h"
#include "updraft/quick_style/WindowPlace.h"
#include "updraft/session_ui/DesktopDesk.h"
#include "updraft/session_ui/DiskDesk.h"
#include "updraft/session_ui/ManageDesk.h"
#include "updraft/session_ui/TerminalDesk.h"
#include "updraft/ui_style/Icons.h"

#include <QFileInfo>
#include <QStandardPaths>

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
    Open open;
    const char* file = nullptr;
    const char* place = nullptr;
    QVariant desk;

    const auto use = [&]<class Desk>(std::unique_ptr<Desk> d, const char* itsFile, const char* itsPlace)
    {
        desk = QVariant::fromValue(d.get());
        open.desk = std::move(d);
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
    else if (kind == CommandAction::Files)
    {
        const QString store = m_settings
                                  ? QFileInfo(m_settings->fileName()).absolutePath()
                                  : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/files";

        use(std::make_unique<DiskDesk>(m_core, machine, name, store, m_settings), "DiskMain", "windows/files");
    }
    else
    {
        use(std::make_unique<DesktopDesk>(m_core, machine, name, m_settings), "DesktopMain", "windows/desktop");
    }

    open.window = quick_style::Engine::shared().window("Updraft.Fleet", file, { { QStringLiteral("desk"), desk } });
    open.window->setIcon(ui_style::fleetIcon());
    quick_style::WindowPlace::keep(m_places, place, *open.window);

    const auto onActiveChanged = [w = open.window.get(), d = open.desk.get()]
    {
        if (w->isActive())
        {
            d->lookedAt();
        }
    };

    connect(open.window.get(), &QWindow::activeChanged, open.desk.get(), onActiveChanged);
    return open;
}

void SessionWindows::open(CommandAction kind, const QString& machine, const QString& name)
{
    const Which which{ kind, machine };
    auto it = m_open.find(which);

    if (it == m_open.end())
    {
        it = m_open.emplace(which, make(kind, machine, name)).first;

        // Closed is gone, and the session with it. Not at once: its own code is still running.
        auto onVisibleChanged = [this, which](bool shown)
        {
            if (shown)
            {
                return;
            }

            auto closeWindow = [this, which]
            {
                m_open.erase(which);
            };

            QMetaObject::invokeMethod(this, std::move(closeWindow), Qt::QueuedConnection);
        };

        connect(it->second.window.get(), &QWindow::visibleChanged, this, std::move(onVisibleChanged));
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
