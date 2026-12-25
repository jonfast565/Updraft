#include "updraft/fleet_ui/SessionWindows.h"
#include "updraft/fleet_ui/DesktopDesk.h"
#include "updraft/fleet_ui/TerminalDesk.h"
#include "updraft/quick_style/Engine.h"
#include "updraft/quick_style/WindowPlace.h"
#include "updraft/ui_style/Icons.h"

namespace updraft::fleet_ui {

using fleet::CommandAction;

SessionWindows::SessionWindows(ConsoleCore *core, QObject *parent) : QObject(parent), m_core(core) {}

SessionWindows::~SessionWindows()
{
    for (auto &[which, o] : m_open) o.window->disconnect(this);
}

SessionWindows::Open SessionWindows::make(CommandAction kind, const QString &machine, const QString &name)
{
    Open o;
    const bool terminal = kind == CommandAction::Terminal;
    if (terminal) o.desk = std::make_unique<TerminalDesk>(m_core, machine, name, m_settings);
    else o.desk = std::make_unique<DesktopDesk>(m_core, machine, name, m_settings);
    const QVariant desk = terminal ? QVariant::fromValue(static_cast<TerminalDesk *>(o.desk.get())) : QVariant::fromValue(static_cast<DesktopDesk *>(o.desk.get()));
    o.window = quick_style::Engine::shared().window("Updraft.Fleet", terminal ? "TerminalMain" : "DesktopMain", {{QStringLiteral("desk"), desk}});
    o.window->setIcon(ui_style::fleetIcon());
    quick_style::WindowPlace::keep(m_places, terminal ? "windows/terminal" : "windows/desktop", *o.window);
    connect(o.window.get(), &QWindow::activeChanged, o.desk.get(), [w = o.window.get(), d = o.desk.get()] { if (w->isActive()) d->lookedAt(); });
    return o;
}

void SessionWindows::open(CommandAction kind, const QString &machine, const QString &name)
{
    const Which which{kind, machine};
    auto it = m_open.find(which);
    if (it == m_open.end()) {
        it = m_open.emplace(which, make(kind, machine, name)).first;
        // Closed is gone, and the session with it. Not at once: its own code is still running.
        connect(it->second.window.get(), &QWindow::visibleChanged, this, [this, which](bool shown) {
            if (!shown) QMetaObject::invokeMethod(this, [this, which] { m_open.erase(which); }, Qt::QueuedConnection);
        });
    }
    quick_style::WindowPlace::bring(*it->second.window);
}

SignDesk *SessionWindows::signing() const
{
    for (const auto &[which, o] : m_open)
        if (o.desk->signsHere()) return o.desk->signing();
    return nullptr;
}

QQuickWindow *SessionWindows::window(CommandAction kind, const QString &machine) const
{
    const auto it = m_open.find({kind, machine});
    return it == m_open.end() ? nullptr : it->second.window.get();
}

SessionDesk *SessionWindows::desk(CommandAction kind, const QString &machine) const
{
    const auto it = m_open.find({kind, machine});
    return it == m_open.end() ? nullptr : it->second.desk.get();
}

} // namespace updraft::fleet_ui
