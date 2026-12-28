// +--------------------------------------------------------------------------------------------------+
// | File:        Presence.h                                                                          |
// | Description: The tray, and notifications through it.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/fleet_ui/FleetWindow.h"
#include "updraft/ui_style/DockIcon.h"
#include "updraft/ui_style/Notifier.h"
#include "updraft/ui_style/TraySink.h"

#include <QSettings>

using namespace updraft;

// The tray, and notifications through it. Without a tray (some Linux desktops) the window just behaves normally.
class Presence
{
public:
    explicit Presence(QSettings* settings);

    notify::Notifier* notifier() { return &m_notifier; }

    // The core raises notifications; `window` is what a click opens.
    void serve(fleet_ui::ConsoleCore* core, fleet_ui::FleetWindow* window);

private:
    ui_style::DockIcon m_dockIcon;
    fleet_ui::FleetTray m_tray;
    ui_style::TraySink m_sink;
    notify::Notifier m_notifier;
};
