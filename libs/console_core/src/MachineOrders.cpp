#include "updraft/console_core/MachineOrders.h"

#include "updraft/base/Time.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/MachineAccounts.h"
#include "updraft/console_core/ScriptNames.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/WakePlan.h"
#include "updraft/fleet_forms/JobControls.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/qt_convert/QtText.h"

#include <QJsonDocument>

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;

MachineOrders::MachineOrders(QtFleetClient* client, CommandSender* sender, ServerCalls* calls, ScriptNames* names,
                             QObject* parent)
    : QObject(parent),
      m_client(client),
      m_sender(sender),
      m_calls(calls),
      m_names(names)
{}

void MachineOrders::vmOp(const QString& machine, fleet::VmEntry::Op op, const QStringList& vms, const QString& snapshot)
{
    fleet::VmEntry entry;
    entry.op = op;
    entry.name = vms.join(QStringLiteral("”, “")).toStdString();
    entry.snapshot = snapshot.toStdString();
    QString summary = vmSummary(entry, MachinesModel::displayName(m_calls->machineById(machine)));

    if (vms.size() > 1)
    {
        summary.replace(QStringLiteral("the VM “"), QStringLiteral("the VMs “"));
    }

    m_sender->requestControl(vmCommand(op, vms, machine, m_sender->lastSerial(), snapshot), summary,
                             QString::fromStdString(fleet::Vms::warning(entry)));
}

void MachineOrders::adoptVm(const QString& machine, const QString& hypervisor, const QString& vm, const QString& name)
{
    fleet::CommandTarget target;
    target.machines = { machine.toStdString() };

    fleet::VmEntry entry;
    entry.op = fleet::VmEntry::Op::Adopt;
    entry.name = name.toStdString();
    entry.hypervisor = hypervisor.toStdString();
    entry.fromVm = vm.toStdString();

    m_sender->requestControl(
        fleet::CommandBuilder::buildVms({ { entry } }, target, base::Time::now(), m_sender->lastSerial(), 60),
        QStringLiteral("Take over the VM “%1” on %2, as “%3”. It can then be started, powered off and reset from here, "
                       "and is never deleted.")
            .arg(vm, MachinesModel::displayName(m_calls->machineById(machine)), name));
}

void MachineOrders::vmCopies(const QString& machine, const fleet::Vms& copies)
{
    if (copies.vms.empty())
    {
        return;
    }

    fleet::CommandTarget target;
    target.machines = { machine.toStdString() };
    QStringList names;

    for (const fleet::VmEntry& e : copies.vms)
    {
        names << QString::fromStdString(e.name);
    }

    const fleet::VmEntry& first = copies.vms.front();
    const QString summary =
        QStringLiteral("Copy the VM “%1” on %2 to “%3”%4.")
            .arg(QString::fromStdString(first.copyOf), MachinesModel::displayName(m_calls->machineById(machine)),
                 names.join(QStringLiteral("”, “")),
                 first.start ? QStringLiteral(" and start %1")
                                   .arg(names.size() == 1 ? QStringLiteral("it") : QStringLiteral("them"))
                             : QString());

    m_sender->requestControl(
        fleet::CommandBuilder::buildVms(copies, target, base::Time::now(), m_sender->lastSerial(), 60), summary);
}

BuiltCommand MachineOrders::jobCommand(fleet::JobControl::Op op, const QString& command, const QStringList& machines,
                                       qint64 lastSerial)
{
    fleet::CommandTarget target;
    target.machines = QtText::toStd(machines);

    // a pause lasts as long as its command is valid (at most a day); stop and resume make sense only soon
    const int minutes = op == fleet::JobControl::Op::Pause ? 24 * 60 : 60;

    return fleet::CommandBuilder::buildJob({ op, command.toStdString() }, target, base::Time::now(), lastSerial,
                                           minutes);
}

BuiltCommand MachineOrders::vmCommand(fleet::VmEntry::Op op, const QStringList& vms, const QString& machine,
                                      qint64 lastSerial, const QString& snapshot)
{
    fleet::CommandTarget target;
    target.machines = { machine.toStdString() };

    return fleet::CommandBuilder::buildVmOp(op, QtText::toStd(vms), target, base::Time::now(), lastSerial, 60,
                                            snapshot.toStdString());
}

QString MachineOrders::vmSummary(const fleet::VmEntry& e, const QString& machineName)
{
    using Op = fleet::VmEntry::Op;
    const QString vm = QString::fromStdString(e.name);
    const QString snapshot = QString::fromStdString(e.snapshot);

    if (e.op == Op::Snapshot)
    {
        return QStringLiteral(
                   "Take the snapshot “%1” of the VM “%2” on %3. A running VM may stand still while its memory is saved.")
            .arg(snapshot, vm, machineName);
    }

    if (e.op == Op::Revert)
    {
        return QStringLiteral("Revert the VM “%1” on %2 to the snapshot “%3”.").arg(vm, machineName, snapshot);
    }

    if (e.op == Op::DeleteSnapshot)
    {
        return QStringLiteral(
                   "Delete the snapshot “%1” of the VM “%2” on %3. The VM must be stopped or suspended; its other snapshots stay.")
            .arg(snapshot, vm, machineName);
    }

    if (e.op == Op::Stop)
    {
        return QStringLiteral("Power off the VM “%1” on %2. What isn't saved in it is lost.").arg(vm, machineName);
    }

    if (e.op == Op::Reset)
    {
        return QStringLiteral("Reset the VM “%1” on %2. What isn't saved in it is lost.").arg(vm, machineName);
    }

    if (e.op == Op::PausePool)
    {
        return QStringLiteral("Pause the build pool “%1” on %2. Jobs that run go on, and no new VM is made.")
            .arg(vm, machineName);
    }

    if (e.op == Op::ResumePool)
    {
        return QStringLiteral("Let the build pool “%1” on %2 go on.").arg(vm, machineName);
    }

    if (e.op == Op::Keep)
    {
        return QStringLiteral("Make the VM “%1” on %2 permanent: nobody can delete it until it is released.")
            .arg(vm, machineName);
    }

    if (e.op == Op::Release)
    {
        return QStringLiteral("Release the VM “%1” on %2. One that was taken over is no longer managed; one the agent "
                              "made can be deleted again.")
            .arg(vm, machineName);
    }

    if (e.op == Op::Shutdown)
    {
        return QStringLiteral("Shut down the VM “%1” on %2.").arg(vm, machineName);
    }

    QString verb = QString::fromStdString(fleet::Vms::opName(e.op));
    verb[0] = verb[0].toUpper();

    return QStringLiteral("%1 the VM “%2” on %3.").arg(verb, vm, machineName);
}

void MachineOrders::controlJobs(fleet::JobControl::Op op, const QList<QJsonObject>& jobs)
{
    using Op = fleet::JobControl::Op;

    if (jobs.isEmpty())
    {
        return;
    }

    const auto timed = std::ranges::count_if(jobs, &JobControls::scheduled);
    const QString later = op == Op::Pause ? whenResumed(timed, jobs.size()) : QString();
    JobMachines machines;

    for (const QJsonObject& job : jobs)
    {
        machines[job.value(u"command").toString()] << job.value(u"machine").toString();
    }

    if (jobs.size() == 1)
    {
        const auto& [command, on] = *machines.begin();

        return m_sender->requestControl(jobCommand(op, command, on, m_sender->lastSerial()),
                                        QStringLiteral("%1 “%2” (%3) on %4.%5")
                                            .arg(JobControls::opText(op), m_names->describeJob(jobs.first()), command,
                                                 MachinesModel::displayName(m_calls->machineById(on.first())), later));
    }

    if (machines.size() == 1 && timed == jobs.size())
    {
        // one schedule: how many machines says more than their names
        const auto& [command, on] = *machines.begin();

        return m_sender->requestControl(jobCommand(op, command, on, m_sender->lastSerial()),
                                        QStringLiteral("%1 the schedule “%2” on %3 machines.%4")
                                            .arg(JobControls::opText(op), m_names->describeJob(jobs.first()))
                                            .arg(on.size())
                                            .arg(later),
                                        {}, {}, true);
    }

    controlSeveral(op, jobs, machines, later);
}

void MachineOrders::controlFitting(int op, const QList<QJsonObject>& jobs)
{
    using Op = fleet::JobControl::Op;
    const Op which = Op(op);

    const bool known = which == Op::Stop || which == Op::Pause || which == Op::Resume;
    if (!known || !m_sender->operatorOrSay())
    {
        return;
    }

    if (const auto fit = JobControls::fit(which, jobs); !fit.isEmpty())
    {
        controlJobs(which, fit);
    }
}

QString MachineOrders::whenResumed(qsizetype timed, qsizetype all)
{
    if (timed == 0)
    {
        return QStringLiteral(" It goes on by itself after 24 hours, or when you resume it.");
    }

    if (timed == all)
    {
        return QStringLiteral(" It stays paused until you resume it.");
    }

    return QStringLiteral(" Schedules stay paused until you resume them. The rest goes on by itself after 24 hours.");
}

void MachineOrders::controlSeveral(fleet::JobControl::Op op, const QList<QJsonObject>& jobs,
                                   const JobMachines& machines, const QString& later)
{
    if (!m_sender->operatorOrSay())
    {
        return;
    }

    QStringList lines;
    std::vector<std::string> all;

    for (const QJsonObject& job : jobs)
    {
        const QString machine = job.value(u"machine").toString();

        lines << QStringLiteral("%1 (%2) on %3")
                     .arg(m_names->describeJob(job), job.value(u"command").toString(),
                          MachinesModel::displayName(m_calls->machineById(machine)));

        if (std::string id = machine.toStdString(); std::ranges::find(all, id) == all.end())
        {
            all.push_back(std::move(id));
        }
    }

    auto commands = jobCommands(op, machines);

    if (!commands)
    {
        return;
    }

    auto sendAll = [this, commands = std::move(*commands)](const keys::KeyRef& key)
    {
        m_sender->sendInTurn(commands, key);
    };

    m_sender->askWhichKey(fleet::CommandAction::Job,
                          QStringLiteral("%1 %2 jobs:\n%3%4")
                              .arg(JobControls::opText(op))
                              .arg(jobs.size())
                              .arg(lines.join(u'\n'), later.isEmpty() ? later : u'\n' + later.trimmed()),
                          {}, m_sender->doubts(all), std::move(sendAll));
}

std::optional<std::vector<fleet::Command>> MachineOrders::jobCommands(fleet::JobControl::Op op,
                                                                      const JobMachines& machines)
{
    std::vector<fleet::Command> commands;

    qint64 last = m_sender->lastSerial();
    for (const auto& [command, on] : machines)
    {
        BuiltCommand built = jobCommand(op, command, on, last);

        if (m_sender->needsTwo(fleet::CommandAction::Job))
        {
            built = fleet::CommandBuilder::byTwoPeople(built);
        }

        if (!built.command)
        {
            emit notice(QString::fromStdString(built.error), Tone::Danger);
            return std::nullopt;
        }

        last = built.command->serial;
        commands.push_back(*built.command);
    }

    return commands;
}

void MachineOrders::requestPicture(const QString& machine, const QString& vm)
{
    fleet::CommandTarget target;
    target.machines = { machine.toStdString() };

    m_sender->requestControl(fleet::CommandBuilder::buildCollect({ {}, { vm.toStdString() } }, target,
                                                                 base::Time::now(), m_sender->lastSerial(), 60),
                             QStringLiteral("Picture the screen of the VM “%1”.").arg(vm));
}

void MachineOrders::controlFiles(fleet::JobControl::Op op, const QString& machine, quint64 operation,
                                 const QString& what)
{
    const fleet::CommandTarget target
    {
        .machines = { machine.toStdString() }
    };

    const int minutes = op == fleet::JobControl::Op::Pause ? 24 * 60 : 60;
    const QString verb = op == fleet::JobControl::Op::Stop ? QStringLiteral("Remove") : JobControls::opText(op);

    m_sender->requestControl(
        fleet::CommandBuilder::buildJob({ op, {}, operation }, target, base::Time::now(), m_sender->lastSerial(),
                                        minutes),
        QStringLiteral("%1 “%2” on %3.").arg(verb, what, MachinesModel::displayName(m_calls->machineById(machine))));
}

// Always asked: it locks somebody out, or lets somebody in.
void MachineOrders::changeAccount(const QString& machine, const fleet::AccountChange& change)
{
    fleet::CommandTarget target;
    target.machines = { machine.toStdString() };
    const QString summary =
        QStringLiteral("%1 on %2.")
            .arg(QString::fromStdString(change.describe()), MachinesModel::displayName(m_calls->machineById(machine)));
    const bool lock = change.op == fleet::AccountChange::Op::Lock;

    m_sender->requestControl(
        fleet::CommandBuilder::buildAccount(change, target, base::Time::now(), m_sender->lastSerial()),
        lock ? summary + QLatin1Char(' ') + MachineAccounts::lockNote() : summary, {}, {}, true);
}

void MachineOrders::askHowToWake(const QStringList& ids)
{
    if (!m_sender->operatorOrSay())
    {
        return;
    }

    const auto done = [this](int status, const QJsonObject& body)
    {
        if (status != 200)
        {
            return notice(ServerCalls::refusal(status, body), Tone::Danger);
        }

        fleet::WakePlan plan;

        const auto answer = base::Json::parse(QJsonDocument(body).toJson(QJsonDocument::Compact).toStdString());
        if (!answer || !fleet::WakePlan::read(*answer, &plan))
        {
            return notice(QStringLiteral("The server's answer makes no sense."), Tone::Danger);
        }

        wake(plan);
    };

    m_client->request("GET", QStringLiteral("/admin/wake?machines=") + ids.join(u','), {}, done);
}

// One approved command for each network, and one question for all of them. Nothing answers a wake packet, so what
// follows is waiting for the machines to report.
void MachineOrders::wake(const fleet::WakePlan& plan)
{
    QStringList lines;
    QStringList missing;
    QStringList everyone;

    for (const auto& m : plan.missing)
    {
        missing << QString::fromStdString(m.name + " " + m.why + ".");
    }

    if (plan.sends.empty())
    {
        return notice(missing.join(u' '), Tone::Warning);
    }

    qint64 last = m_sender->lastSerial();
    std::size_t woken = 0; // a wake command names the machine that sends, not those it wakes
    std::vector<fleet::Command> commands;

    for (const auto& s : plan.sends)
    {
        woken += s.machines.size();

        QStringList names;

        for (const std::string& id : s.machines)
        {
            names << MachinesModel::displayName(m_calls->machineById(QString::fromStdString(id)));
        }

        fleet::CommandTarget target;
        target.machines = { s.sender };
        BuiltCommand built = fleet::CommandBuilder::buildWake(s.wake, target, base::Time::now(), last);

        if (built.command && plan.sends.size() > 1 && m_sender->needsTwo(fleet::CommandAction::Wake))
        {
            built = fleet::CommandBuilder::byTwoPeople(built);
        }

        if (!built.command)
        {
            return notice(QString::fromStdString(built.error), Tone::Danger);
        }

        last = built.command->serial;
        commands.push_back(*built.command);
        lines << QStringLiteral("Wake %1 through %2.")
                     .arg(names.join(QStringLiteral(", ")), QString::fromStdString(s.senderName));
        everyone << names;
    }

    everyone.removeDuplicates(); // one with two network cards

    const PushController::Done done = [this, everyone](bool ok, const QString& message)
    {
        if (ok)
        {
            emit notice(
                QStringLiteral("%1 Waiting for %2 to report.").arg(message, everyone.join(QStringLiteral(", "))),
                Tone::Success);
        }
    };

    if (commands.size() == 1)
    {
        return m_sender->requestControl({ commands.front(), {} }, (lines + missing).join(u' '), {}, done, woken > 1);
    }

    if (woken == 1 && m_sender->sendsAtOnce(commands.front()))
    {
        return m_sender->sendInTurn(std::move(commands), keys::KeyRef::saved(), done);
    }

    auto then = [this, commands = std::move(commands), done](const keys::KeyRef& key)
    {
        m_sender->sendInTurn(commands, key, done);
    };

    m_sender->askWhichKey(fleet::CommandAction::Wake, (lines + missing).join(u'\n'), {}, {}, std::move(then));
}

} // namespace updraft::fleet_ui
