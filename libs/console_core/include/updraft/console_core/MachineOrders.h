// +--------------------------------------------------------------------------------------------------+
// | File:        MachineOrders.h                                                                     |
// | Description: What a click on a machine, a job or a VM asks for: makes the command and the        |
// |              question about it.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/JobControl.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/ui_style/Theme.h"

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <map>
#include <optional>
#include <vector>

namespace updraft::fleet
{

struct WakePlan;

} // namespace updraft::fleet

namespace updraft::fleet_ui
{

class CommandSender;
class QtFleetClient;
class ScriptNames;
class ServerCalls;

// What a click on a machine, a job or a VM asks for: makes the command and the question about it. CommandSender
// approves and sends it.
class UPDRAFT_CONSOLE_CORE_EXPORT MachineOrders : public QObject
{
    Q_OBJECT
public:
    MachineOrders(QtFleetClient* client, CommandSender* sender, ServerCalls* calls, ScriptNames* names,
                  QObject* parent = nullptr);

    // Stop, pause or resume a job, or one op on a VM: a command for that one machine, approved once the key is given.
    static BuiltCommand jobCommand(fleet::JobControl::Op op, const QString& command, const QStringList& machines,
                                   qint64 lastSerial);
    static BuiltCommand vmCommand(fleet::VmEntry::Op op, const QStringList& vms, const QString& machine,
                                  qint64 lastSerial, const QString& snapshot = {});
    // The question before it is approved: what it does and, for a revert or a deleted snapshot, what is lost (""
    // otherwise).
    static QString vmSummary(const fleet::VmEntry& e, const QString& machineName);
    // One of the host's own VMs, by the name its hypervisor shows, and what it is called here.
    void adoptVm(const QString& machine, const QString& hypervisor, const QString& vm, const QString& name);
    void vmCopies(const QString& machine, const fleet::Vms& copies); // all of one VM
    void vmOp(const QString& machine, fleet::VmEntry::Op op, const QStringList& vms, const QString& snapshot);
    void requestPicture(const QString& machine, const QString& vm);
    // The jobs one by one, on every machine: "Stop 3 jobs:\nScript (bash) on Lab host\n...". One question for all of
    // them.
    void controlJobs(fleet::JobControl::Op op, const QList<QJsonObject>& jobs);
    // The same for those of them that it makes sense for; `op` as a window has it, so any number.
    void controlFitting(int op, const QList<QJsonObject>& jobs);
    // One operation with files, by its number in the queue of the machine; `what` names it for the person.
    void controlFiles(fleet::JobControl::Op op, const QString& machine, quint64 operation, const QString& what);
    void changeAccount(const QString& machine, const fleet::AccountChange& change);
    void askHowToWake(const QStringList& machines);

signals:
    void notice(const QString& text, updraft::ui_style::Tone tone);

private:
    using JobMachines =
        std::map<QString, QStringList>; // one command controls one command's work, on any of its machines

    void wake(const fleet::WakePlan& plan);
    static QString whenResumed(qsizetype timed, qsizetype all); // of the paused jobs: those that are schedules
    void controlSeveral(fleet::JobControl::Op op, const QList<QJsonObject>& jobs, const JobMachines& machines,
                        const QString& later);
    // None, and a notice says why, when one of them can't be made.
    std::optional<std::vector<fleet::Command>> jobCommands(fleet::JobControl::Op op, const JobMachines& machines);

    QtFleetClient* m_client;
    CommandSender* m_sender;
    ServerCalls* m_calls;
    ScriptNames* m_names;
};

} // namespace updraft::fleet_ui
