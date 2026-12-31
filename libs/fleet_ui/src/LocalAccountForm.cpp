#include "updraft/fleet_ui/LocalAccountForm.h"

#include "updraft/base/Version.h"
#include "updraft/base/VersionRange.h"
#include "updraft/console_core/MachineAccounts.h"
#include "updraft/qt_convert/QtTime.h"

#include <QLocale>

#include <utility>

namespace updraft::fleet_ui
{

LocalAccountForm::LocalAccountForm(QObject* parent)
    : SendForm(parent)
{
    connect(&m_howLong, &HowLong::changed, this, &LocalAccountForm::changed);
}

void LocalAccountForm::use(const fleet::AccountChange& change)
{
    m_change = change;
    m_other = m_untold && !m_known.contains(name());

    if (change.minutes)
    {
        m_howLong.set(*change.minutes);
    }

    emit changed();
}

fleet::AccountChange LocalAccountForm::change() const
{
    fleet::AccountChange change = m_change;
    change.minutes = timed() ? m_howLong.value() : std::nullopt;

    return change;
}

void LocalAccountForm::begin()
{
    m_change = {};
    m_howLong.set(60);
    m_other = false;
    emit changed();
}

void LocalAccountForm::learn(const QJsonObject& accounts, QSet<QString>* names)
{
    const auto report = MachineAccounts::read(accounts);

    m_untold = m_untold || !report || !report->whole || !report->reason.empty();

    if (!report)
    {
        return;
    }

    for (const auto& account : report->accounts)
    {
        if (account.fixed != AccountReport::Fixed::System)
        {
            names->insert(QString::fromStdString(account.name));
        }
    }
}

void LocalAccountForm::setMachines(const QJsonArray& machines)
{
    QSet<QString> names;

    m_untold = false;

    for (const QJsonValue& machine : machines)
    {
        learn(machine[u"accounts"].toObject(), &names);
    }

    m_known = QStringList(names.begin(), names.end());
    m_known.sort(Qt::CaseInsensitive);

    if (!name().isEmpty())
    {
        m_other = m_untold && !m_known.contains(name()); // one that was filled in is found once the lists are there
    }

    emit changed();
}

QStringList LocalAccountForm::names() const
{
    return m_untold && !m_known.isEmpty() ? m_known + QStringList{ tr("Another name…") } : m_known;
}

int LocalAccountForm::chosen() const
{
    return m_other ? int(m_known.size()) : int(m_known.indexOf(name()));
}

void LocalAccountForm::setChosen(int at)
{
    if (at < 0 || at >= names().size() || at == chosen())
    {
        return;
    }

    m_other = at == m_known.size();
    m_change.name = m_other ? std::string() : m_known[at].toStdString();
    emit changed();
}

QString LocalAccountForm::nameHint() const
{
    return typing() ? tr("Some machines don't report their accounts, so the name can't be looked up there.")
                    : QString();
}

QString LocalAccountForm::refusal(const QJsonObject& machine) const
{
    const auto report = MachineAccounts::read(machine.value(u"accounts").toObject());

    return report && !m_change.name.empty() ? MachineAccounts::said(m_change.refusal(*report)) : QString();
}

QStringList LocalAccountForm::ops() const
{
    return { tr("Lock"), tr("Unlock"), tr("Make administrator"), tr("Take administrator rights") };
} // as AccountChange::Op

void LocalAccountForm::setOp(int op)
{
    if (op < 0 || op >= ops().size() || op == this->op())
    {
        return;
    }

    m_change.op = fleet::AccountChange::Op(op);
    emit changed();
}

void LocalAccountForm::setName(const QString& n)
{
    if (std::exchange(m_change.name, n.toStdString()) != n.toStdString())
    {
        emit changed();
    }
}

QString LocalAccountForm::nameProblem() const
{
    return m_change.name.empty() ? QString() : QString::fromStdString(fleet::AccountChange::nameProblem(m_change.name));
}

QString LocalAccountForm::problem() const
{
    const QString name = QString::fromStdString(fleet::AccountChange::nameProblem(m_change.name));

    return name.isEmpty() && timed() ? m_howLong.problem() : name;
}

QString LocalAccountForm::sentence() const
{
    return QString::fromStdString(change().describe());
}

QStringList LocalAccountForm::cautions() const
{
    QStringList out;

    if (m_change.op == fleet::AccountChange::Op::Lock)
    {
        out << MachineAccounts::lockNote();
    }

    if (timed())
    {
        out << MachineAccounts::adminNote();
    }

    return out;
}

QString LocalAccountForm::takenBy() const
{
    return tr(
        "Only machines whose settings allow it do this. Root, the agent's own account and the last administrator stay as they are.\n\nThe account is a local one of each machine, not one of a directory. No password is set or sent.");
}

BuiltCommand LocalAccountForm::build(const Order& o) const
{
    return fleet::CommandBuilder::buildAccount(change(), o.target, QtTime::toStd(o.now), o.lastSerial, o.minutes);
}

} // namespace updraft::fleet_ui
