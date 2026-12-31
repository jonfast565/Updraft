// +--------------------------------------------------------------------------------------------------+
// | File:        PushPlan.h                                                                          |
// | Description: What a command would do, worked out from what the console already knows.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace updraft::fleet_ui
{

// What a command would do, worked out from what the console already knows. Pure: no windows, no network.
struct PushPlan
{
    struct Skip
    {
        QString id;
        QString name;
        QString reason;
    };

    QStringList receive; // online or stale: will get it at their next report
    QStringList waiting; // offline: gets it only if it is back before the command expires
    QList<Skip> skipped; // matched the target but nothing to do (already there, doesn't run the product)

    int matched() const { return int(receive.size() + waiting.size() + skipped.size()); }
};

} // namespace updraft::fleet_ui
