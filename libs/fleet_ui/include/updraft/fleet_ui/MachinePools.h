// +--------------------------------------------------------------------------------------------------+
// | File:        MachinePools.h                                                                      |
// | Description: The build pools of a machine: how many VMs wait and work, why one makes no more,    |
// |              and what failed last.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/PoolReport.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_ui/Export.h"

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

class ConsoleCore;

// The build pools of a machine: how many VMs wait and work, why one makes no more, and what failed last.
class UPDRAFT_FLEET_UI_EXPORT MachinePools : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachineVms")
    Q_PROPERTY(
        updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // name, line, standing, tone, failed, goes
public:
    explicit MachinePools(ConsoleCore* core, QObject* parent = nullptr);
    void show(const QString& machine, const QJsonObject& facts);

    RowsModel* rows() { return &m_rows; }

    int count() const { return m_rows.count(); }

    Q_INVOKABLE void pause(const QString& pool, bool on);

private:
    static QString line(const fleet::PoolReport& pool);
    static QString standing(const fleet::PoolReport& pool);
    static QString failure(const fleet::PoolReport& pool, const QDateTime& now);

    ConsoleCore* m_core;
    QString m_machine;
    RowsModel m_rows;
};

} // namespace updraft::fleet_ui
