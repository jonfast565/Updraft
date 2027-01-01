#include "updraft/session_ui/TransfersDesk.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/MachineOrders.h"
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet/JobControl.h"
#include "updraft/fleet/MachineLetter.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ResultText.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/session_ui/DiskWords.h"
#include "updraft/ui_style/Theme.h"

#include <QPointer>

#include <algorithm>

namespace updraft::fleet_ui
{

using files::Listed;
using ui_style::Tone;

TransfersDesk::TransfersDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_timer(core->client()),
      m_got(core)
{
    m_timer.setInterval(kPollMs);
    m_timer.setTopics({ QStringLiteral("files"), QStringLiteral("commands") });
    connect(&m_timer, &LiveTimer::timeout, this, &TransfersDesk::poll);
    connect(&m_board, &TransferBoard::opened, this, &TransfersDesk::fetch);
    connect(&m_board, &TransferBoard::asked, this, &TransfersDesk::onAsked);
    connect(core->client(), &QtFleetClient::machinesChanged, this, &TransfersDesk::rebuild); // their names
    connect(core->session(), &SessionController::changed, this, &TransfersDesk::rebuild);    // what the role allows

    const auto onKeys = [this](bool)
    {
        m_read.clear(); // what was closed may open now
        rebuild();
    };

    connect(core->client(), &QtFleetClient::keysChanged, this, onKeys);
}

void TransfersDesk::setShown(bool on)
{
    if (on == m_onScreen)
    {
        return;
    }

    m_onScreen = on;

    if (!on)
    {
        return m_timer.stop();
    }

    m_timer.start();
    poll();
}

void TransfersDesk::restart()
{
    m_got.of(m_limit == Limit::Command ? m_only : QString());
    ++m_round;
    m_queues.clear();
    m_results.clear();
    m_read.clear();
    m_more.clear();
    m_closed.clear();
    m_problem.clear();
    m_known = false;
    m_board.clear();
    emit changed();

    if (m_onScreen)
    {
        poll();
    }
}

void TransfersDesk::empty()
{
    restart();
}

void TransfersDesk::onlyMachines(const QStringList& machines)
{
    if (m_limit == Limit::Machines && m_machines == machines)
    {
        return;
    }

    m_limit = Limit::Machines;
    m_machines = machines;
    restart();
}

void TransfersDesk::onlyCommand(const QJsonObject& command)
{
    const QString id = command.value(u"id").toString();
    const bool same = m_limit == Limit::Command && m_only == id;

    m_limit = Limit::Command;
    m_only = id;
    m_command = command;

    if (!same)
    {
        m_board.only(id);
        restart();
    }
}

// It is limited, but not to anything yet.
bool TransfersDesk::nobody() const
{
    return m_limit == Limit::Machines ? m_machines.isEmpty() : m_limit == Limit::Command && m_only.isEmpty();
}

void TransfersDesk::poll()
{
    if (!m_core->client()->configured() || nobody())
    {
        return;
    }

    const auto then = [this](void (TransfersDesk::*take)(int, const QJsonObject&))
    {
        return [this, self = QPointer(this), round = m_round, take](int status, const QJsonObject& body)
        {
            if (self && round == m_round)
            {
                (this->*take)(status, body);
            }
        };
    };

    if (m_limit == Limit::Command)
    {
        m_got.look();
        m_core->client()->poll(QStringLiteral("/admin/commands/%1/machines").arg(m_only),
                               then(&TransfersDesk::takeResults));
    }

    m_core->client()->poll(QStringLiteral("/admin/files/queue"), then(&TransfersDesk::take));
}

void TransfersDesk::take(int status, const QJsonObject& body)
{
    m_problem = status == 200 ? QString() : ServerCalls::refusal(status, body);

    if (status == 200)
    {
        m_known = true;
        m_queues.clear();

        for (const QJsonValue& one : body.value(u"machines").toArray())
        {
            m_queues.insert(one[u"machine"].toString(), one.toObject());
        }
    }

    rebuild();
}

void TransfersDesk::takeResults(int status, const QJsonObject& body)
{
    if (status != 200)
    {
        return;
    }

    for (const QJsonValue& one : body.value(u"machines").toArray())
    {
        m_results.insert(one[u"machine"].toString(), one.toObject());
    }

    rebuild();
}

// Which machines it is about: with the ones first that have something to do, each group by name.
QStringList TransfersDesk::shown() const
{
    QStringList ids = m_limit == Limit::Command ? m_core->resultsDesk()->machinesOf(m_command) : m_queues.keys();

    const auto other = [this](const QString& id)
    {
        return m_limit == Limit::Machines && !m_machines.contains(id);
    };

    ids.removeIf(other);

    const auto isBefore = [this](const QString& a, const QString& b)
    {
        const bool first = m_queues.value(a).value(u"open").toInt() > 0;
        const bool second = m_queues.value(b).value(u"open").toInt() > 0;

        return first != second
                   ? first
                   : QString::localeAwareCompare(MachinesModel::displayName(m_core->calls()->machineById(a)),
                                                 MachinesModel::displayName(m_core->calls()->machineById(b))) < 0;
    };

    std::ranges::stable_sort(ids, isBefore);
    return ids;
}

double TransfersDesk::far(const QJsonObject& said)
{
    const int thousandths = said.value(u"thousandths").toInt(-1);

    return thousandths < 0 ? -1 : thousandths / 1000.0;
}

TransferBoard::Machine TransfersDesk::machineOf(const QString& id) const
{
    const QJsonObject queue = m_queues.value(id);
    TransferBoard::Machine machine;

    machine.id = id;
    machine.name = MachinesModel::displayName(m_core->calls()->machineById(id));
    machine.open = queue.value(u"open").toInt();
    machine.more = m_more.value(id);
    machine.progress = machine.open ? far(queue) : -1;
    machine.listable = !queue.isEmpty();
    machine.mayAlter = true;
    machine.whyNot = whyNot();
    machine.line = machine.open ? tr("%1 to do").arg(machine.open) : tr("Nothing left to do");
    machine.tone = int(machine.open ? Tone::Accent : Tone::Neutral);

    if (m_limit == Limit::Command)
    {
        sayResult(&machine);
    }

    if (const QString why = m_closed.value(id); !why.isEmpty())
    {
        machine.line += QStringLiteral(" · ") + why;
        machine.tone = int(Tone::Warning);
        machine.listable = false;
    }

    return machine;
}

void TransfersDesk::sayResult(TransferBoard::Machine* machine) const
{
    const QJsonObject result = m_results.value(machine->id);
    const QString outcome = result.value(u"outcome").toString();
    const QString why = DiskWords::reason(result.value(u"code").toString());
    const bool bad = outcome == u"failed" || outcome == u"refused";
    const bool done = outcome == u"applied";

    machine->open = done || bad ? 0 : 1;
    machine->progress = done || bad || result.isEmpty() ? -1 : far(result[u"files"].toObject());
    machine->line = result.isEmpty() ? tr("No answer yet") : bad && !why.isEmpty() ? why : ResultText::outcome(result);
    machine->tone = int(bad ? Tone::Danger : done ? Tone::Success : result.isEmpty() ? Tone::Neutral : Tone::Accent);
}

void TransfersDesk::rebuild()
{
    std::vector<TransferBoard::Machine> machines;

    for (const QString& id : shown())
    {
        machines.push_back(machineOf(id));
    }

    m_board.put(machines);

    for (const TransferBoard::Machine& one : machines)
    {
        if (m_onScreen && m_board.isOpen(one.id))
        {
            fetch(one.id);
        }
    }

    emit changed();
}

// Once for each report of the machine.
void TransfersDesk::fetch(const QString& machine)
{
    const QString received = m_queues.value(machine).value(u"received").toString();

    if (received.isEmpty() || m_read.value(machine) == received)
    {
        return;
    }

    m_read.insert(machine, received);

    const auto onAnswer = [this, self = QPointer(this), round = m_round, machine](int status, const QJsonObject& body)
    {
        if (!self || round != m_round)
        {
            return;
        }

        if (status != 200)
        {
            m_read.remove(machine); // with the next round
            return;
        }

        takeQueue(machine, body);
    };

    m_core->client()->poll(QStringLiteral("/admin/files/queue/%1").arg(machine), onAnswer);
}

void TransfersDesk::takeQueue(const QString& machine, const QJsonObject& body)
{
    const std::string id = machine.toStdString();
    std::string why;
    const auto text = m_core->privateScripts()->letter(fleet::MachineLetter::aboutQueue(id), id,
                                                       body.value(u"sealed").toString().toStdString(), &why);
    const auto told = text ? base::Json::parse(*text) : std::nullopt;

    if (!told)
    {
        m_closed.insert(machine, DiskWords::closed(why));
        return rebuild();
    }

    std::vector<Listed> all;

    for (const base::Json& one : (*told)["operations"].array())
    {
        if (const auto listed = Listed::read(one))
        {
            all.push_back(*listed);
        }
    }

    m_closed.remove(machine);
    m_more.insert(machine, int((*told)["more"].asInt()));
    m_board.told(machine, all, true);
    rebuild();
}

void TransfersDesk::onAsked(const QString& machine, const Listed& one, int what)
{
    using Op = fleet::JobControl::Op;

    if (what == TransferBoard::ShowPlace)
    {
        return;
    }

    m_core->orders()->controlFiles(what == TransferBoard::Pause    ? Op::Pause
                                   : what == TransferBoard::Resume ? Op::Resume
                                                                   : Op::Stop,
                                   machine, one.number, DiskWords::title(one));
}

void TransfersDesk::add()
{
    m_core->openPush(fleet::CommandAction::FileJob, {});
}

int TransfersDesk::state() const
{
    return !m_board.empty() ? Shown : !m_problem.isEmpty() ? Failed : m_known ? Empty : Loading;
}

QString TransfersDesk::emptyTitle() const
{
    switch (state())
    {
    case Loading:
        return tr("Loading");
    case Failed:
        return tr("The transfers can't be loaded");
    case Empty:
        return tr("No transfers in the last day");
    default:
        return {};
    }
}

QString TransfersDesk::emptyWords() const
{
    return state() == Failed ? m_problem : QString();
}

QString TransfersDesk::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

} // namespace updraft::fleet_ui
