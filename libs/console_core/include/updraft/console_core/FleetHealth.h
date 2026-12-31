// +--------------------------------------------------------------------------------------------------+
// | File:        FleetHealth.h                                                                       |
// | Description: Which machines need a person, and how many keep every rule.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"

#include <QDateTime>
#include <QJsonArray>
#include <QString>

namespace updraft::fleet_ui
{

// Which machines need a person, and how many keep every rule.
class UPDRAFT_CONSOLE_CORE_EXPORT FleetHealth
{
public:
    struct Attention
    {
        QString id;
        QString name;
        QString presence;
        QString reason;
        int severity = 0;
    };

    static QList<Attention> attention(const QJsonArray& machines, const QDateTime& now, int limit = 5);
    static int compliantMachines(const QJsonArray& machines); // no failing rule, nothing unknown and nothing excepted
};

} // namespace updraft::fleet_ui
