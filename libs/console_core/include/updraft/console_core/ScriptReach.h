// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptReach.h                                                                       |
// | Description: Who a run reaches, from what the console knows: a machine's platform and whether it |
// |              is online.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/fleet_forms/PushPlanner.h"

#include <QHash>
#include <QSet>

namespace updraft::fleet_ui
{

// Who a run reaches, from what the console knows: a machine's platform and whether it is online. Whether its owner
// allows the language only the agent knows.
class UPDRAFT_CONSOLE_CORE_EXPORT ScriptReach
{
public:
    // names: will run it, will when back in time, have no such language
    QStringList run;
    QStringList offline;
    QStringList cannot;

    int machines() const { return int(run.size() + offline.size() + cannot.size()); }

    QString text(const QString& language)
        const; // "12 machines will run it · 2 offline (only if back in time) · 1 can't run Zsh"
    static ScriptReach of(const QJsonArray& machines, const PushTarget& target, const QString& interpreter);
    static QStringList platforms(const QJsonArray& machines, const PushTarget& target);
};

} // namespace updraft::fleet_ui
