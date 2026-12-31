#include "ApproverRows.h"

#include "ChosenApprover.h"
#include "ListCheck.h"

#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/people_ui/ApproversDesk.h"

namespace updraft::fleet_ui
{

using base::Time;
using certs::Renewal;
using certs::RenewalRound;
using keys::KnownFleet;
using ui_style::Tone;

QList<QVariantMap> ApproverRows::all() const
{
    QList<QVariantMap> rows;

    if (m_work.round())
    {
        rows << fleetRows() << requestRows();

        for (const auto kind : { Account::Kind::Person, Account::Kind::Service, Account::Kind::Automation })
        {
            rows << approverRows(kind);
        }
    }

    return rows;
}

QList<QVariantMap> ApproverRows::fleetRows() const
{
    QList<QVariantMap> rows;

    const int at = m_work.file() ? ApproverChange::modeOf(*m_work.file()) : -1;
    rows << QVariantMap
    {
        {
            "key",
            ChosenApprover::kFleet
        },
        {
            "group",
            ApproversDesk::tr("Fleet")
        },
        {
            "text",
            ApproversDesk::tr("Everyday work")
        },
        {
            "line",
            at >= 0         ? ApproversDesk::modes()[at]
            : m_work.file() ? ApproversDesk::tr("Set one by one")
                            : ApproversDesk::tr("No trust file yet")
        },
        {
            "tone",
            int(Tone::Neutral)
        }
    };

    if (m_work.file())
    {
        rows << QVariantMap
        {
            {
                "key",
                ChosenApprover::kTrust
            },
            {
                "group",
                ApproversDesk::tr("Fleet")
            },
            {
                "text",
                ApproversDesk::tr("Trust file")
            },
            {
                "line",
                QString::fromStdString(m_reach.text())
            },
            {
                "tone",
                int(m_reach.late.empty() ? Tone::Neutral : Tone::Warning)
            }
        };
    }

    return rows;
}

QList<QVariantMap> ApproverRows::requestRows() const
{
    QList<QVariantMap> rows;

    const auto states = m_work.states();
    for (int i = 0; i < states.size(); ++i)
    {
        const Renewal& request = m_work.round()->requests[std::size_t(i)];
        const bool isExpected =
            (ListCheck::proven(states[i]) && m_check.vouched()) || states[i] == Renewal::State::NewAccount;
        rows << QVariantMap
        {
            {
                "key",
                QStringLiteral("ask:") + QString::fromStdString(request.fingerprint())
            },
            {
                "group",
                ApproversDesk::tr("Waiting")
            },
            {
                "text",
                QString::fromStdString(request.account())
            },
            {
                "line",
                m_check.waitsAs(states[i])
            },
            {
                "tone",
                int(isExpected ? Tone::Neutral : Tone::Warning)
            }
        };
    }

    return rows;
}

QList<QVariantMap> ApproverRows::approverRows(Account::Kind kind) const
{
    QList<QVariantMap> rows;

    if (!m_work.file())
    {
        return rows;
    }

    for (const Account& account : m_work.file()->accounts)
    {
        if (account.kind == kind)
        {
            rows << approverRow(account);
        }
    }

    return rows;
}

QVariantMap ApproverRows::approverRow(const Account& account)
{
    const QString state = ApproverChange::stateOf(account, Time::now());
    const bool ends = account.until() - Time::now() <= account.renewBefore();
    return QVariantMap
    {
        { "key", QStringLiteral("id:") + QString::fromStdString(account.id) },
        {
            "group", account.kind == Account::Kind::Person
                         ? ApproversDesk::tr("People")
                         : ApproversDesk::tr("Servers and automation")
        },
        { "text", QString::fromStdString(account.name()) },
        {
            "line", !state.isEmpty()      ? state
                    : account.may.empty() ? ApproversDesk::tr("Nothing")
                                          : FleetTrust::mayText(account)
        },
        { "tone", int(ends ? Tone::Warning : Tone::Neutral) }
    };
}

} // namespace updraft::fleet_ui
