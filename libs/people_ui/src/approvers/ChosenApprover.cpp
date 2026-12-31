#include "ChosenApprover.h"

#include "ListCheck.h"

#include "updraft/certs/ReadOut.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/PushAgain.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/people_ui/ApproversDesk.h"

namespace updraft::fleet_ui
{

using base::Time;
using certs::Renewal;
using certs::RenewalRound;
using keys::KnownFleet;
using ui_style::Tone;

namespace
{

constexpr std::size_t kMostLate = 50; // shown; the figure says how many there are

}

ChosenApprover::ChosenApprover(ConsoleCore* core, const ApprovalsDesk& work, const ListCheck& check,
                               const fleet::TrustReach& reach)
    : m_core(core),
      m_work(work),
      m_check(check),
      m_reach(reach),
      m_facts({ "name", "value" }),
      m_late({ "name", "line" })
{}

std::optional<Renewal> ChosenApprover::chosenRequest() const
{
    if (!m_key.startsWith(u"ask:") || !m_work.round())
    {
        return std::nullopt;
    }

    const std::string fingerprint = m_key.section(u':', 1).toStdString();
    std::optional<Renewal> found;

    for (const Renewal& request : m_work.round()->requests)
    {
        if (request.fingerprint() == fingerprint)
        {
            found = request;
        }
    }

    return found;
}

std::optional<Account> ChosenApprover::chosenAccount() const
{
    if (!m_key.startsWith(u"id:") || !m_work.file())
    {
        return std::nullopt;
    }

    const Account* account = m_work.file()->find(m_key.section(u':', 1).toStdString());

    return account ? std::optional(*account) : std::nullopt;
}

void ChosenApprover::look()
{
    m_request = chosenRequest();
    m_account = chosenAccount();

    const bool trust = m_key == kTrust && m_work.file();

    if (!m_request && !m_account && !trust && m_work.round())
    {
        m_key = kFleet; // it is gone
    }

    m_late.put({});

    if (trust)
    {
        putReach();
    }
    else if (m_request)
    {
        putRequest();
    }
    else if (m_account)
    {
        putApprover();
    }
    else
    {
        m_facts.put({});
    }
}

void ChosenApprover::put(const QList<QPair<QString, QString>>& facts)
{
    QList<QVariantMap> rows;

    for (const auto& [name, value] : facts)
    {
        rows << QVariantMap
        {
            {
                "key",
                QString::number(rows.size())
            },
            {
                "name",
                name
            },
            {
                "value",
                value
            }
        };
    }

    m_facts.put(rows);
}

// Not the fingerprint: it has to come from whoever made the key.
void ChosenApprover::putRequest()
{
    put(
    {
        { ApproversDesk::tr("Account"), QString::fromStdString(m_request->account()) },
        {
            ApproversDesk::tr("Key ends in"), QString::fromStdString(certs::ReadOut::tail(m_request->fingerprint()))
        }
    });
}

void ChosenApprover::putReach()
{
    const auto number = [](std::size_t n)
    {
        return QString::number(n);
    };

    QList<QPair<QString, QString>> facts
    {
        {
            ApproversDesk::tr("Number"),
            QString::number(m_work.file()->serial)
        },
        {
            ApproversDesk::tr("Approved"),
            ApproverChange::day(m_work.file()->issued)
        },
        {
            ApproversDesk::tr("Have it"),
            number(m_reach.have)
        }
    };

    if (!m_reach.late.empty())
    {
        facts << qMakePair(ApproversDesk::tr("Behind"), number(m_reach.late.size()));
    }

    if (m_reach.silent > 0)
    {
        facts << qMakePair(ApproversDesk::tr("Don't say"), number(m_reach.silent));
    }

    put(facts);

    QList<QVariantMap> rows;

    for (const auto& l : m_reach.late)
    {
        if (std::size_t(rows.size()) == kMostLate)
        {
            break;
        }

        const QDateTime seen = QDateTime::fromString(QString::fromStdString(l.lastSeen), Qt::ISODate);
        rows << QVariantMap
        {
            {
                "key",
                QString::fromStdString(l.machine)
            },
            {
                "name",
                QString::fromStdString(l.name)
            },
            {
                "line",
                QString::fromStdString(l.text()) +
                    (seen.isValid()
                         ? ApproversDesk::tr(", seen %1")
                               .arg(MachinesModel::relativeTime(seen, QDateTime::currentDateTimeUtc()).toLower())
                         : QString())
            }
        };
    }

    m_late.put(rows);
}

QString ChosenApprover::moreLate() const
{
    return m_key == kTrust && m_reach.late.size() > kMostLate
               ? ApproversDesk::tr("And %1 more.").arg(m_reach.late.size() - kMostLate)
               : QString();
}

int ChosenApprover::kind() const
{
    return m_request         ? ApproversDesk::Request
           : m_account       ? ApproversDesk::Approver
           : m_key == kTrust ? ApproversDesk::Reach
                             : ApproversDesk::Fleet;
}

void ChosenApprover::putApprover()
{
    const Account& account = *m_account;
    QList<QPair<QString, QString>> facts;

    if (account.name() != account.id)
    {
        facts << qMakePair(ApproversDesk::tr("Account"), QString::fromStdString(account.id));
    }

    facts << qMakePair(ApproversDesk::tr("May"),
                       account.may.empty() ? ApproversDesk::tr("Nothing") : FleetTrust::mayText(account))
          << qMakePair(ApproversDesk::tr("Machines"),
                       account.allMachines
                           ? ApproversDesk::tr("All")
                           : PushAgain::whom({ false, {}, account.machines }, m_core->client()->machines()));

    for (const AccountCertificate& c : account.certificates)
    {
        facts << qMakePair(account.certificates.size() < 2       ? ApproversDesk::tr("Certificate")
                           : &c == &account.certificates.front() ? ApproversDesk::tr("Old certificate")
                                                                 : ApproversDesk::tr("New certificate"),
                           ApproversDesk::tr("Until %1").arg(ApproverChange::day(c.until)) + u'\n' +
                               ApproverChange::fingerprint(c.fingerprint()));
    }

    put(facts);
}

Renewal::State ChosenApprover::requestState() const
{
    const auto states = m_work.states();
    for (int i = 0; i < states.size(); ++i)
    {
        if (m_request && m_work.round()->requests[std::size_t(i)].fingerprint() == m_request->fingerprint())
        {
            return states[i];
        }
    }

    return Renewal::State::NoProof;
}

QString ChosenApprover::name() const
{
    return m_request                        ? QString::fromStdString(m_request->account())
           : m_account                      ? QString::fromStdString(m_account->name())
           : kind() == ApproversDesk::Reach ? ApproversDesk::tr("Trust file")
                                            : ApproversDesk::tr("Everyday work");
}

QString ChosenApprover::about() const
{
    if (m_request)
    {
        return m_check.waitsAs(requestState());
    }

    if (kind() == ApproversDesk::Reach)
    {
        return QString::fromStdString(m_reach.text());
    }

    if (!m_account)
    {
        return {};
    }

    const QString state = ApproverChange::stateOf(*m_account, Time::now());
    const QString kind = ApproverChange::kindName(m_account->kind);

    return state.isEmpty() ? kind : ApproversDesk::tr("%1 · %2").arg(kind, state);
}

QString ChosenApprover::advice() const
{
    if (kind() == ApproversDesk::Reach)
    {
        return m_reach.late.empty()
                   ? QString()
                   : ApproversDesk::tr("They still trust keys that were revoked since, until the certificates end.");
    }

    if (!m_request)
    {
        return {};
    }

    if (ListCheck::proven(requestState()) && !m_check.vouched())
    {
        return ApproversDesk::tr("The server says so. Have whoever asked read out the fingerprint.");
    }

    switch (requestState())
    {
    case Renewal::State::Ready:
        return ApproversDesk::tr("Approved with the key the account has now.");
    case Renewal::State::Alone:
        return ApproversDesk::tr("Approved with the key it has now. Renew it only if it is still needed.");
    case Renewal::State::Granted:
        return ApproversDesk::tr("Its certificate is listed.");
    case Renewal::State::Rival:
        return ApproversDesk::tr(
            "One may use a stolen key. Have whoever asked read out the fingerprint, by phone for example.");
    case Renewal::State::NewAccount:
    case Renewal::State::NoProof:
        break;
    }

    if (keys::KeyRing::shared().holds(m_request->fingerprint()))
    {
        return ApproversDesk::tr("Made on this computer.");
    }

    return ApproversDesk::tr("Nothing proves who asked. Have them read out the fingerprint, by phone for example.");
}

} // namespace updraft::fleet_ui
