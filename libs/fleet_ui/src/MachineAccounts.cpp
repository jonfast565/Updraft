#include "updraft/fleet_ui/MachineAccounts.h"

#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/results/RefusalWords.h"

#include <QJsonDocument>

namespace updraft::fleet_ui {

using Is = AccountReport::Is;
using Op = fleet::AccountChange::Op;

MachineAccounts::MachineAccounts(ConsoleCore *core, QObject *parent) : QObject(parent), m_core(core), m_rows({"name", "line", "end", "ticked"}) {}

void MachineAccounts::show(const QString &machine, const QJsonObject &report)
{
    if (machine != m_machine) m_chosen.clear();
    m_machine = machine;
    m_report = read(report);
    rebuild();
}

std::optional<AccountReport> MachineAccounts::read(const QJsonObject &report)
{
    const auto j = report.isEmpty() ? std::nullopt : base::Json::parse(QJsonDocument(report).toJson(QJsonDocument::Compact).toStdString());
    return j ? AccountReport::read(*j) : std::nullopt;
}

QString MachineAccounts::said(const std::string &refusal)
{
    if (refusal.empty()) return {};
    QString words = QString::fromStdString(results::RefusalWords::of(refusal));
    words[0] = words[0].toUpper();
    return words + QLatin1Char('.');
}

void MachineAccounts::rebuild()
{
    QList<QVariantMap> rows;
    if (!m_report || !m_report->find(m_chosen.toStdString())) m_chosen.clear();
    for (const auto &a : m_report ? m_report->accounts : std::vector<AccountReport::Account>{}) {
        QStringList line;
        if (a.admin == Is::Yes) line << tr("Administrator");
        if (a.admin == Is::Unknown) line << tr("Perhaps an administrator");
        const auto when = QDateTime::fromString(QString::fromStdString(a.last), Qt::ISODate);
        if (a.last == "never") line << tr("never signed in");
        else if (when.isValid()) line << tr("last signed in %1").arg(MachinesModel::relativeTime(when, QDateTime::currentDateTimeUtc()));
        QString text = line.join(QStringLiteral(", "));
        if (!text.isEmpty()) text[0] = text[0].toUpper();
        const QString name = QString::fromStdString(a.name);
        rows << QVariantMap{{"key", name}, {"name", name}, {"line", text}, {"end", a.enabled == Is::No ? tr("Locked") : a.enabled == Is::Unknown ? tr("Unknown") : QString()}, {"ticked", name == m_chosen}};
    }
    m_rows.put(rows);
    emit changed();
}

QString MachineAccounts::note() const
{
    if (!m_report) return {};
    if (!m_report->reason.empty()) return m_report->reason == "unsupported" ? tr("This system's accounts can't be read.") : m_report->reason == "domain-controller" ? tr("A domain controller has only the domain's accounts.") : tr("The machine could not read them.");
    return m_report->whole ? QString() : tr("There are more than these.");
}

QString MachineAccounts::lockNote() { return tr("Who is signed in stays signed in until they sign out."); }

QString MachineAccounts::refusal(const fleet::AccountChange &c) const
{
    if (!m_report || c.name.empty()) return tr("Choose an account first.");
    return said(c.refusal(*m_report));
}

QVariantList MachineAccounts::acts() const
{
    const AccountReport::Account *a = m_report ? m_report->find(m_chosen.toStdString()) : nullptr;
    const auto act = [&](Op op, const QString &text) {
        const QString why = refusal({op, m_chosen.toStdString()});
        return QVariantMap{{"op", QString::fromStdString(fleet::AccountChange::opName(op))}, {"text", text}, {"on", why.isEmpty()}, {"why", why}};
    };
    return {a && a->enabled == Is::No ? act(Op::Unlock, tr("Unlock…")) : act(Op::Lock, tr("Lock…")),
            a && a->admin == Is::No ? act(Op::Admin, tr("Make administrator…")) : act(Op::NoAdmin, tr("Take administrator rights…"))};
}

void MachineAccounts::choose(const QString &name)
{
    m_chosen = name;
    rebuild();
}

void MachineAccounts::act(const QString &op)
{
    const auto what = fleet::AccountChange::opFrom(op.toStdString());
    const fleet::AccountChange c{what.value_or(Op::Lock), m_chosen.toStdString()};
    if (what && refusal(c).isEmpty()) m_core->changeAccount(m_machine, c);
}

} // namespace updraft::fleet_ui
