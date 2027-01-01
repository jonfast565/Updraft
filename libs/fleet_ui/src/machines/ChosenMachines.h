// +--------------------------------------------------------------------------------------------------+
// | File:        ChosenMachines.h                                                                    |
// | Description: The machines that are chosen on the page: what they are called, how they are, and   |
// |              what can't be done with them.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/CommandAction.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace updraft::fleet_ui
{

class ConsoleCore;
class MachineList;
class MachinesDesk;
class MachinesModel;

// The machines that are chosen on the page: what they are called, how they are, and what can't be done with them.
class ChosenMachines
{
public:
    ChosenMachines(const MachinesDesk& desk, ConsoleCore* core, const MachinesModel& machines, const MachineList& list)
        : m_desk(desk),
          m_core(core),
          m_machines(machines),
          m_list(list)
    {}

    QStringList ids() const;

    int count() const { return int(ids().size()); }

    QString text() const;            // "3 machines", or the one's name
    QVariantList byPresence() const; // [{status, tone, machines}]
    QStringList sleepers() const;    // those not online
    QString wakeText() const;        // one machine is woken at once, several are asked about
    QStringList names(const QStringList& ids) const;

    static constexpr int kMostSessions = 8;           // each is a window of its own
    QString whyNotOpen(fleet::CommandAction a) const; // a session with each: too many, or one's system can't do it
    void open(fleet::CommandAction a) const;
    QString whyNotForget() const;

private:
    QJsonObject machine(const QString& id) const;

    const MachinesDesk& m_desk;
    ConsoleCore* m_core;
    const MachinesModel& m_machines;
    const MachineList& m_list;
};

} // namespace updraft::fleet_ui
