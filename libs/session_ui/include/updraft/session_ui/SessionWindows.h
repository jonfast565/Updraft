// +--------------------------------------------------------------------------------------------------+
// | File:        SessionWindows.h                                                                    |
// | Description: The windows of the terminals and screens opened from the console: one a machine and |
// |              kind.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/session_ui/Export.h"
#include "updraft/session_ui/SessionDesk.h"

#include <QQuickWindow>

#include <map>
#include <memory>

namespace updraft::fleet_ui
{

// The windows of the terminals and screens opened from the console: one a machine and kind. Closing one ends its
// session.
class UPDRAFT_SESSION_UI_EXPORT SessionWindows : public QObject
{
    Q_OBJECT
public:
    explicit SessionWindows(ConsoleCore* core, QObject* parent = nullptr);
    ~SessionWindows() override;

    void setSettings(QSettings* settings) { m_settings = settings; } // instead of the application's

    void keepIn(QSettings* places) { m_places = places; } // where they were; outlives this

    void open(fleet::CommandAction kind, const QString& machine, const QString& name); // or bring up the one there is
    ApproveDesk* approving() const; // of the window that asks about a key just now
    QQuickWindow* window(fleet::CommandAction kind, const QString& machine) const;
    SessionDesk* desk(fleet::CommandAction kind, const QString& machine) const;

private:
    struct Open
    {
        std::unique_ptr<SessionDesk> desk;
        std::unique_ptr<QQuickWindow> window;
    }; // the window goes first

    using Which = std::pair<fleet::CommandAction, QString>;
    Open make(fleet::CommandAction kind, const QString& machine, const QString& name);

    ConsoleCore* m_core;
    QSettings* m_settings = nullptr;
    QSettings* m_places = nullptr;
    std::map<Which, Open> m_open;
};

} // namespace updraft::fleet_ui
