#include "updraft/console_core/CommandSender.h"

#include "updraft/console_core/ApprovalQuestion.h"
#include "updraft/console_core/DraftWatcher.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/console_core/PendingWatcher.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KnownFleet.h"

#include <QPointer>

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;

CommandSender::CommandSender(const Around& around, QObject* parent)
    : QObject(parent),
      m_client(around.client),
      m_session(around.session),
      m_trust(around.trust),
      m_joinDesk(around.joinDesk),
      m_pending(around.pending),
      m_drafts(around.drafts),
      m_private(around.privately)
{}

bool CommandSender::operatorOrSay()
{
    if (m_session->gate()->may("operator"))
    {
        return true;
    }

    emit notice(m_session->gate()->why("operator"), Tone::Neutral);
    return false;
}

bool CommandSender::needsTwo(fleet::CommandAction action) const
{
    return fleet::Rights::needsTwo(m_trust->trust(), action);
}

QString CommandSender::doubts(const std::vector<std::string>& machines) const
{
    return m_joinDesk->doubts(machines);
}

// `warning`: what is lost for good. `doubt`: why a machine may not be the one it is called.
void CommandSender::askWhichKey(fleet::CommandAction action, const QString& summary, const QString& warning,
                                const QString& doubt, std::function<void(const keys::KeyRef&)> then)
{
    const QString text =
        needsTwo(action) ? summary + QStringLiteral(" Needs two approvals: it waits for another person.") : summary;

    askKey(
    {
        QStringLiteral("Approve and send"), text,
        warning.isEmpty() || doubt.isEmpty() ? warning + doubt : warning + u' ' + doubt,
        QStringLiteral("Approve and send"), !warning.isEmpty()
    },
           std::move(then));
}

void CommandSender::askKey(const ApprovalQuestion& question, std::function<void(const keys::KeyRef&)> then)
{
    const auto answer = [this, self = QPointer(this), then = std::move(then)](const ApprovalQuestion::Approved& s)
    {
        if (!self || s.key.none())
        {
            return;
        }

        m_lastKey = s.key;
        then(s.key);
    };

    if (m_askToApprove)
    {
        m_askToApprove(question, answer);
    }
}

bool CommandSender::harmless(const fleet::Command& c)
{
    using VmOp = fleet::VmEntry::Op;

    if (c.allMachines || !c.hostGroups.empty() || c.machines.size() != 1)
    {
        return false;
    }

    if (c.action == fleet::CommandAction::Wake)
    {
        return true;
    }

    if (c.action == fleet::CommandAction::Job)
    {
        return c.job.op == fleet::JobControl::Op::Pause || c.job.op == fleet::JobControl::Op::Resume;
    }

    if (c.action == fleet::CommandAction::Collect)
    {
        return c.collect.names.empty() && c.collect.vms.size() == 1;
    }

    if (c.action != fleet::CommandAction::Vm || c.vms.vms.size() != 1)
    {
        return false;
    }

    const VmOp op = c.vms.vms.front().op;

    return op == VmOp::Start || op == VmOp::Resume || op == VmOp::Suspend || op == VmOp::Snapshot ||
           op == VmOp::PausePool || op == VmOp::ResumePool;
}

bool CommandSender::sendsAtOnce(const fleet::Command& c)
{
    auto& ring = keys::KeyRing::shared();

    return harmless(c) && !needsTwo(c.action) && ring.approver() && ring.approvalKey().ok();
}

void CommandSender::requestControl(const BuiltCommand& built, const QString& summary, const QString& warning,
                                   PushController::Done done, bool ask)
{
    if (!operatorOrSay())
    {
        return;
    }

    if (!built.command)
    {
        emit notice(QString::fromStdString(built.error), Tone::Danger);
        return;
    }

    const bool wakes =
        built.command->action == fleet::CommandAction::Wake; // what it names is who sends, and any of them may
    const QString doubt = wakes ? QString() : doubts(built.command->machines);

    if (!ask && warning.isEmpty() && doubt.isEmpty() && sendsAtOnce(*built.command))
    {
        return sendAtOnce(*built.command, summary, std::move(done));
    }

    auto then = [this, built, done = std::move(done)](const keys::KeyRef& key)
    {
        sendApproved(built, key, done);
    };

    askWhichKey(built.command->action, summary, warning, doubt, std::move(then));
}

// With the second signature its action needs, if it does.
void CommandSender::sendApproved(const BuiltCommand& built, const keys::KeyRef& key, PushController::Done done)
{
    const BuiltCommand ready =
        built.command && needsTwo(built.command->action) ? fleet::CommandBuilder::byTwoPeople(built) : built;
    if (ready.command)
    {
        sendCommand(*ready.command, key, std::move(done));
    }
    else
    {
        emit notice(QString::fromStdString(ready.error), Tone::Danger);
    }
}

void CommandSender::sendInTurn(std::vector<fleet::Command> commands, const keys::KeyRef& key, PushController::Done done)
{
    if (commands.empty())
    {
        return;
    }

    const fleet::Command first = commands.front();

    commands.erase(commands.begin());
    m_lastSent = std::max<qint64>(m_lastSent, commands.empty() ? 0 : commands.back().serial); // theirs are taken

    auto sendNext = [this, rest = std::move(commands), key, done = std::move(done)](bool ok, const QString& message)
    {
        if (ok && rest.empty() && done)
        {
            return done(ok, message);
        }

        if (ok)
        {
            return sendInTurn(rest, key, done);
        }

        if (!rest.empty())
        {
            emit notice(QStringLiteral("%1 %2 more were not sent.").arg(message).arg(rest.size()), Tone::Danger);
        }
    };

    sendCommand(first, key, std::move(sendNext));
}

void CommandSender::sendAtOnce(const fleet::Command& command, const QString& summary, PushController::Done done)
{
    if (m_onTheWay.contains(summary))
    {
        return;
    }

    m_onTheWay.insert(summary);

    auto onSent = [this, summary, done = std::move(done)](bool ok, const QString& message)
    {
        m_onTheWay.remove(summary);

        if (done)
        {
            return done(ok, message);
        }

        if (ok)
        {
            emit notice(summary + u' ' + message,
                        Tone::Success); // nothing was asked, so this says what was done
        }
    };

    sendCommand(command, keys::KeyRef::saved(), std::move(onSent));
}

void CommandSender::sendCommand(const fleet::Command& given, const keys::KeyRef& key, PushController::Done done,
                                const PrivateScripts::To& to)
{
    const auto approver = keys::ApprovalKey::load(key);
    std::string why;
    const auto stamped =
        approver.ok() ? PushController::stamp(m_client, given, keys::ApprovalKey::publicKeyOf(approver.key), &why)
                      : std::nullopt;

    if (!stamped)
    {
        const QString text = QString::fromStdString(approver.ok() ? why : approver.error);

        emit notice(text, Tone::Danger);

        if (done)
        {
            done(false, text);
        }

        return;
    }

    const fleet::Command command = *stamped;

    m_lastSent = std::max<qint64>(m_lastSent, command.serial);

    const bool script = command.action == fleet::CommandAction::RunScript;
    const bool sealed = script || command.action == fleet::CommandAction::FileJob;
    const BuiltCommand out = sealed ? m_private->seal(command, key, to) : BuiltCommand{ command, {} };

    if (!out.command)
    {
        // never in clear instead
        const QString why = QStringLiteral("Not sent. %1").arg(QString::fromStdString(out.error));

        emit notice(why, Tone::Danger);

        if (done)
        {
            done(false, why);
        }

        return;
    }

    auto onPushed = [this, script, id = QString::fromStdString(command.id), command, key, to,
                     done = std::move(done)](bool ok, const QString& message)
    {
        if (!ok && m_session->ended())
        {
            auto again = [this, command, key, done, to]
            {
                sendCommand(command, key, done, to);
            };

            m_session->rememberUnsent(QStringLiteral("Your command"), std::move(again));
        }

        if (ok && script)
        {
            m_approvedScripts.remember(id, command.script);
        }

        if (ok)
        {
            m_drafts->sent(command);
        }

        emit notice(message, ok ? Tone::Success : Tone::Danger);

        if (done)
        {
            done(ok, message);
        }

        if (ok && !command.needsTwo && hasResults(command))
        {
            emit answersExpected(id);
        }
    };

    PushController::send(m_client, *out.command, key, std::move(onPushed));
}

bool CommandSender::hasResults(const fleet::Command& c)
{
    using A = fleet::CommandAction;
    static const QSet<A> others{ A::Job, A::Terminal, A::Desktop, A::Manage, A::Files, A::FileJob, A::Wake };

    return !others.contains(c.action);
}

qint64 CommandSender::lastSerial() const
{
    const std::string me = account();

    return std::max({ PushPlanner::highestSerial(m_client->commands(), me), m_pending->highestSerial(me), m_lastSent });
}

// The account that is likely to approve next: of the key used last, else of the saved one. "" when it is not known.
std::string CommandSender::account() const
{
    const auto last =
        m_lastKey.none() || m_lastKey.isSaved() ? keys::ApprovalKey() : keys::ApprovalKey::load(m_lastKey);
    const auto saved = keys::KeyRing::shared().approver();
    const std::string key = last.ok() ? keys::ApprovalKey::publicKeyOf(last.key)
                            : saved   ? saved->publicKey
                                      : std::string();
    const auto who = key.empty() ? std::nullopt : keys::KnownFleet::shared().holder(key);

    return who ? who->id : std::string();
}

} // namespace updraft::fleet_ui
