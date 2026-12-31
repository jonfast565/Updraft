// +--------------------------------------------------------------------------------------------------+
// | File:        FleetSnapshot.h                                                                     |
// | Description: What the console knew at one poll, reduced to what can change into an event.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"

#include <QHash>
#include <QSet>
#include <QString>

namespace updraft::fleet_ui
{

// What the console knew at one poll, reduced to what can change into an event.
struct FleetSnapshot
{
    QHash<QString, QString> presence;        // machine id -> Online / Stale / Offline / NeverSeen
    QHash<QString, QString> names;           // machine id -> display name
    QSet<QString> failing;                   // "machine|rule"
    QHash<QString, QString> ruleTitles;      // rule id -> title
    QHash<QString, QString> trippedCommands; // command id -> description, for commands over the failure threshold
};

} // namespace updraft::fleet_ui
