#include "updraft/fleet_ui/RightsForm.h"

#include "updraft/fleet_ui/FleetTrust.h"
#include "updraft/fleet_ui/ServerReason.h"
#include "updraft/fleet_ui/VmFacts.h"
#include "updraft/model/ApproverLabel.h"

#include <algorithm>

namespace updraft::fleet_ui
{

namespace
{

constexpr Account::Kind kKinds[] = { Account::Kind::Person, Account::Kind::Service, Account::Kind::Automation };

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

bool has(const std::vector<std::string>& list, const std::string& one)
{
    return std::find(list.begin(), list.end(), one) != list.end();
}

}

RightsForm::RightsForm(QObject* parent)
    : QObject(parent),
      m_rows({ "text", "ticked" })
{
    connect(&m_machines, &TargetModel::changed, this, &RightsForm::changed);
}

void RightsForm::offer(const QJsonArray& machines, std::function<QString(const QString&)> doubt, const QString& server)
{
    m_server = server;
    m_known = machines;
    m_doubt = std::move(doubt);
}

void RightsForm::begin(const certs::Renewal& request, const TrustFile& file)
{
    m_request = request;
    m_file = file;
    m_account = {};
    m_kind = Account::Kind::Person;
    m_may = ApproverChange::usual(m_kind);
    countOthers(file, {});
    open();
}

void RightsForm::countOthers(const TrustFile& file, const std::string& mine)
{
    m_automated.clear();

    for (const Account& a : file.accounts)
    {
        if (a.kind == Account::Kind::Automation && a.id != mine)
        {
            m_automated.insert(a.machines.begin(), a.machines.end());
        }
    }
}

QString RightsForm::tooMany() const
{
    std::set<std::string> all = m_automated;

    if (const Account* old = replaced(); old && old->kind == Account::Kind::Automation)
    {
        return {}; // it takes over that one's machines
    }

    if (automation())
    {
        for (const std::string& id : m_machines.target().machines)
        {
            all.insert(id);
        }
    }

    return !automation() || all.size() <= Account::kMaxAutomated
               ? QString()
               : tr("Automation may reach at most %1 machines, over all its accounts. This would be %2.")
                     .arg(Account::kMaxAutomated)
                     .arg(all.size());
}

// Machines from which it would reach more than themselves.
QString RightsForm::reachesFurther() const
{
    QStringList hosts, servers;

    if (!automation())
    {
        return {};
    }

    const auto chosen = m_machines.target().machines;
    for (const QJsonValue& m : m_known)
    {
        if (!has(chosen, m[u"id"].toString().toStdString()))
        {
            continue;
        }

        const QString host = m[u"hostname"].toString(), label = m[u"label"].toString(),
                      name = !label.isEmpty()  ? label
                             : !host.isEmpty() ? host
                                               : m[u"id"].toString().left(8);

        if (!VmFacts::vmsOf(m[u"facts"].toObject()).isEmpty())
        {
            hosts << name;
        }

        const QJsonArray at = m[u"computer"][u"addresses"].toArray();
        const bool same = !host.isEmpty() && (m_server.compare(host, Qt::CaseInsensitive) == 0 ||
                                              m_server.startsWith(host + u'.', Qt::CaseInsensitive));
        if (!m_server.isEmpty() && (same || at.contains(m_server)))
        {
            servers << name;
        }
    }

    QStringList out;

    if (!hosts.isEmpty())
    {
        out << tr("Virtual machines run on %1, so it reaches those, too.").arg(hosts.join(QStringLiteral(", ")));
    }

    if (!servers.isEmpty())
    {
        out << tr("The fleet server runs on %1.").arg(servers.join(QStringLiteral(", ")));
    }

    return out.join(u' ');
}

void RightsForm::begin(const Account& account, const TrustFile& file)
{
    countOthers(file, account.id);
    m_request.reset();
    m_file = {};
    m_account = account;
    m_kind = account.kind;
    m_may = account.may;
    open();
}

void RightsForm::open()
{
    m_label.clear();
    m_place = 0;
    QJsonArray all = m_known; // with those it has and the server doesn't list: nothing is approved or dropped unseen

    for (const std::string& id : m_account.machines)
    {
        if (std::none_of(m_known.begin(), m_known.end(),
                         [&](const QJsonValue& m)
                         {
                             return m[u"id"].toString() == q(id);
                         }))
        {
            all.append(QJsonObject{ { "id", q(id) } });
        }
    }

    m_machines.setMachines(all);
    m_machines.choose({ false, {}, m_account.machines });
    m_machines.setKind(TargetModel::Chosen);
    show();
    emit asked();
}

void RightsForm::show()
{
    static const std::string kCommand = "command:";
    QList<QVariantMap> rows;

    for (const std::string& r : ApproverChange::possible(m_kind))
    {
        rows << QVariantMap
        {
            {
                "key",
                q(r)
            },
            {
                "text",
                q(r.starts_with(kCommand) ? r.substr(kCommand.size()) : r)
            },
            {
                "ticked",
                has(m_may, r)
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

QString RightsForm::title() const
{
    return granting() ? tr("Grant %1").arg(account()) : tr("Rights of %1").arg(account());
}

QStringList RightsForm::places() const
{
    QStringList out{ tr("A new account") };

    for (const Account& a : m_file.accounts)
    {
        out << tr("In place of %1, which is revoked").arg(q(a.name()));
    }

    return out;
}

void RightsForm::setPlace(int at)
{
    m_place = at;
    emit changed();
}

// One that takes another's place gets that one's rights, kind and name.
QString RightsForm::takes() const
{
    const Account* a = replaced();
    return a ? tr("It gets the rights of %1: %2.")
                   .arg(q(a->name()), a->may.empty() ? tr("nothing") : FleetTrust::mayText(*a))
             : QString();
}

std::vector<std::string> RightsForm::sorted(std::vector<std::string> a)
{
    std::sort(a.begin(), a.end());
    return a;
}

bool RightsForm::otherMachines() const
{
    return automation() && sorted(m_machines.target().machines) != sorted(m_account.machines);
}

QStringList RightsForm::kinds()
{
    QStringList out;

    for (const auto k : kKinds)
    {
        out << ApproverChange::kindName(k);
    }

    return out;
}

int RightsForm::kind() const
{
    return int(std::find(std::begin(kKinds), std::end(kKinds), m_kind) - std::begin(kKinds));
}

QString RightsForm::doubt() const
{
    QStringList out;

    if (automation() && m_doubt)
    {
        for (const std::string& id : m_machines.target().machines)
        {
            if (const QString why = m_doubt(q(id)); !why.isEmpty())
            {
                out << why;
            }
        }
    }

    const QString vouches =
        out.size() > 1 ? out.first() + u' ' + tr("And %1 more.").arg(out.size() - 1) : out.join(QString());
    QStringList all{ reachesFurther(), vouches };
    all.removeAll(QString());
    return all.join(u' ');
}

void RightsForm::setKind(int at)
{
    if (at < 0 || at >= int(std::size(kKinds)) || at == kind())
    {
        return;
    }

    m_kind = kKinds[at];
    m_may = ApproverChange::usual(m_kind);
    show();
}

QString RightsForm::labelProblem() const
{
    const std::string label = m_label.trimmed().toStdString();

    if (!granting() || replaced() || label.empty())
    {
        return {};
    }

    if (!ApproverLabel::valid(label))
    {
        return tr("One line of up to %1 characters that all show.").arg(int(ApproverLabel::kMaxLength));
    }

    const std::string folded = ApproverLabel::folded(label);
    const auto same = std::find_if(m_file.accounts.begin(), m_file.accounts.end(),
                                   [&](const Account& a)
                                   {
                                       return ApproverLabel::folded(a.name()) == folded;
                                   });
    return same == m_file.accounts.end() ? QString() : tr("It looks the same as the name of another account.");
}

QString RightsForm::rightsProblem() const
{
    if (replaced())
    {
        return {};
    }

    const std::string why = m_kind == Account::Kind::Service  ? Right::serviceProblem(may())
                            : m_kind == Account::Kind::Person ? Right::personProblem(may())
                                                              : Right::automationProblem(may());
    return why.empty() ? QString() : ServerReason::text(400, q(why));
}

QString RightsForm::whyNot() const
{
    if (granting() && !replaced() && m_may.empty())
    {
        return tr("Tick what it may do.");
    }

    if (automation() && m_machines.ticked() == 0)
    {
        return tr("Tick its machines.");
    }

    if (const QString many = tooMany(); !many.isEmpty())
    {
        return many;
    }

    if (!granting() && may() == sorted(m_account.may) && !otherMachines())
    {
        return tr("Nothing is different.");
    }

    return labelProblem().isEmpty() && rightsProblem().isEmpty() ? QString() : tr("Something above is not right.");
}

// A right this version does not know has no box, and stays as it is.
void RightsForm::toggle(const QString& right)
{
    const std::string r = right.toStdString();
    const auto it = std::find(m_may.begin(), m_may.end(), r);
    if (it != m_may.end())
    {
        m_may.erase(it);
    }
    else
    {
        m_may.push_back(r);
    }

    show();
}

std::vector<std::string> RightsForm::may() const
{
    auto out = m_may;
    std::sort(out.begin(), out.end());
    return out;
}

void RightsForm::submit()
{
    if (!whyNot().isEmpty())
    {
        return;
    }

    const Account* old = replaced();
    const std::vector<std::string> machines = automation() ? m_machines.target().machines : std::vector<std::string>();
    ApproverChange change =
        granting() ? ApproverChange::grant(*m_request, old ? old->id : std::string(),
                                           { m_kind, m_label.trimmed().toStdString(), may(), machines }, old)
                   : ApproverChange::rights(m_account, may(), otherMachines() ? std::optional(machines) : std::nullopt);

    if (automation())
    {
        change = ApproverChange::automation(std::move(change), m_machines.text(), doubt());
    }

    emit finished();
    emit wanted(change);
}

} // namespace updraft::fleet_ui
