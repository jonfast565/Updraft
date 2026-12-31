// +--------------------------------------------------------------------------------------------------+
// | File:        TickedMachines.h                                                                    |
// | Description: Machines in a list with a tick each: text, line, end, ticked.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/RowsModel.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>

namespace updraft::fleet_ui
{

// Machines in a list with a tick each: text, line, end, ticked.
class TickedMachines
{
public:
    using More = std::function<QVariantMap(const QJsonObject& machine)>; // its line and end

    TickedMachines();

    RowsModel* rows() { return &m_rows; }

    int count() const { return m_rows.count(); }

    int ticks() const { return int(m_ticked.size()); }

    void put(const QJsonArray& machines, const More& more); // who is gone is not ticked any more
    void tick(const QString& machine);                      // or takes the tick away

    void clear() { m_ticked.clear(); }

    QStringList all() const;
    QStringList ticked() const; // as they are listed

private:
    RowsModel m_rows;
    QSet<QString> m_ticked;
};

} // namespace updraft::fleet_ui
