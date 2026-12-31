#include "updraft/fleet_forms/ApproverChange.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/certs/ReadOut.h"
#include "updraft/fleet/Rights.h"
#include "updraft/qt_convert/QtTime.h"

#include <QLocale>

#include <algorithm>

namespace updraft::fleet_ui
{

using certs::Renewal;
using certs::RenewalRound;
using certs::TrustEditor;
using fleet::ApprovalMode;

namespace
{

constexpr const char* kGone = "that request is no longer there";
constexpr const char* kOther =
    "something changed since: the request no longer proves itself, or another key waits under the same name. Look at it again";

}

QString ApproverChange::q(const std::string& s)
{
    return QString::fromStdString(s);
}

const Renewal* ApproverChange::find(const RenewalRound& round, const std::string& fingerprint)
{
    const auto hasFingerprint = [&](const Renewal& r)
    {
        return r.fingerprint() == fingerprint;
    };

    const auto it = std::ranges::find_if(round.requests, hasFingerprint);

    return it == round.requests.end() ? nullptr : &*it;
}

Renewal::State ApproverChange::standing(const RenewalRound& round, const Renewal& request, const TrustFile& file)
{
    return Renewal::states(round.requests, file)[std::size_t(&request - round.requests.data())];
}

ApproverChange ApproverChange::renewAll(const ApprovalsDesk& desk)
{
    QStringList who;

    const auto states = desk.states();
    for (int i = 0; i < states.size(); ++i)
    {
        if (states[i] == Renewal::State::Ready)
        {
            who << q(desk.round()->requests[std::size_t(i)].account());
        }
    }

    return
    {
        QStringLiteral("Renew certificates"),
        QStringLiteral("New certificates for: %1.").arg(who.join(QStringLiteral(", "))),
        {},
        QStringLiteral("Renew"),
        {},
        {}
    };
}

ApproverChange ApproverChange::grant(const Renewal& request, const std::string& instead, const TrustEditor::Entry& who,
                                     const Account* replaced)
{
    ApproverChange change = grantWords(q(request.account()), q(instead), who);

    if (replaced)
    {
        change.warning += u' ' + atTheLatest(*replaced, base::Time::now());
    }

    Account next;
    next.may = replaced ? replaced->may : who.may;
    next.kind = replaced ? replaced->kind : who.kind;

    const auto edit = [fingerprint = request.fingerprint(), instead, who,
                       kind = next.kind](bool shorter) -> ApprovalsDesk::Edit
    {
        return [=](TrustEditor& e, const RenewalRound& round) -> std::string
        {
            const Renewal* one = find(round, fingerprint);

            if (!one)
            {
                return kGone;
            }

            const auto lasts = ApprovalsDesk::validity(kind, shorter);

            if (instead.empty())
            {
                return e.add(one->request(), who, lasts);
            }

            e.forgetReleasesOf(instead, round.releases);
            return e.replace(instead, one->request(), lasts);
        };
    };

    change.shorter = replaced && replaced->isShort();
    change.edit = edit(change.shorter);
    change.readOut = request.fingerprint();

    if (next.kind == Account::Kind::Person && next.runsCode())
    {
        change.lasting = edit;
    }

    return change;
}

ApproverChange ApproverChange::grantWords(const QString& id, const QString& old, const TrustEditor::Entry& who)
{
    ApproverChange change;

    if (old.isEmpty())
    {
        change =
        {
            QStringLiteral("Grant %1").arg(id),
            QStringLiteral("%1 may approve: %2.").arg(id, q(base::Text::join(who.may, ", "))),
            {},
            QStringLiteral("Grant"),
            QStringLiteral("%1 may approve now.").arg(id),
            {}
        };
    }
    else
    {
        change =
        {
            QStringLiteral("Replace %1").arg(old),
            QStringLiteral("%1 gets the rights of %2.").arg(id, old),
            QStringLiteral(
                "What %1 approved counts no longer: the policy and releases have to be approved again.")
                .arg(old),
            QStringLiteral("Replace"),
            QStringLiteral("%1 is revoked, and %2 is in its place.").arg(old, id),
            {},
            true
        };
    }

    return change;
}

// Without a proof, or with a rival, it takes the fingerprint as its owner reads it out.
ApproverChange ApproverChange::renew(const Renewal& request, const Account& account, Renewal::State state, bool checked)
{
    const QString id = q(request.account());
    const QString key = QStringLiteral("key ending in %1").arg(q(certs::ReadOut::tail(request.fingerprint())));
    const bool proven = checked && !certs::ReadOut::needed(state);

    const auto edit = [fingerprint = request.fingerprint(), kind = account.kind,
                       proven](bool shorter) -> ApprovalsDesk::Edit
    {
        return [=](TrustEditor& e, const RenewalRound& round) -> std::string
        {
            const Renewal* one = find(round, fingerprint);

            if (!one)
            {
                return kGone;
            }

            if (proven && certs::ReadOut::needed(standing(round, *one, e.file())))
            {
                return kOther; // nobody was asked for its fingerprint
            }

            e.keepReleasesOf(one->account(), round.releases);

            const auto lasts = ApprovalsDesk::validity(kind, shorter);

            return one->provenBy(e.file()) ? e.renew(*one, lasts) : e.renew(one->request(), lasts);
        };
    };

    ApproverChange change
    {
        QStringLiteral("Renew %1").arg(id),
        QStringLiteral("A new certificate for %1, %2.").arg(id, key),
        proven ? QString()
        : state == Renewal::State::Rival
            ? QStringLiteral("Another key waits under the name %1, too. One may be a thief's.").arg(id)
            : QStringLiteral("This request does not prove that it comes from %1.").arg(id),
        QStringLiteral("Renew"),
        QStringLiteral("%1 has a new certificate.").arg(id),
        edit(account.isShort()),
        false,
        {},
        account.isShort()
    };

    if (account.kind == Account::Kind::Person && account.runsCode())
    {
        change.lasting = edit;
    }
    else
    {
        change.summary =
            QStringLiteral("%1 more days for %2, %3.").arg(Account::lasts(account.kind).count() / 24).arg(id, key);
    }

    if (!proven)
    {
        change.readOut = request.fingerprint();
    }

    return change;
}

QString ApproverChange::atTheLatest(const Account& a, base::TimePoint now)
{
    return a.until() <= now
               ? QString()
               : QStringLiteral(
                     "Machines that are off hear of it when they are back. For those that never do, the key ends on %1.")
                     .arg(day(a.until()));
}

// The main key is asked for with this in sight.
ApproverChange ApproverChange::automation(ApproverChange c, const QString& machines, const QString& doubt)
{
    c.summary += QStringLiteral(" On %1, without a person.").arg(machines);
    c.warning = QStringLiteral("Whoever has the fleet server can do this there, too.") +
                (doubt.isEmpty() ? QString() : u' ' + doubt);
    return c;
}

ApproverChange ApproverChange::rights(const Account& a, const std::vector<std::string>& may,
                                      const std::optional<std::vector<std::string>>& machines)
{
    const QString name = q(a.name());
    return
    {
        QStringLiteral("Change rights"),
        QStringLiteral("%1 may approve: %2.")
            .arg(name, may.empty() ? QStringLiteral("nothing") : q(base::Text::join(may, ", "))),
        {},
        QStringLiteral("Change"),
        QStringLiteral("The rights of %1 are changed.").arg(name),
        [id = a.id, may, machines](TrustEditor& e, const RenewalRound&)
        {
            const std::string why = e.allow(id, may);

            return why.empty() && machines ? e.reach(id, *machines) : why;
        }
    };
}

ApproverChange ApproverChange::dropOld(const Account& a)
{
    const QString name = q(a.name());
    return
    {
        QStringLiteral("End old certificate"),
        QStringLiteral("Of %1, only the newer certificate counts from now on.").arg(name),
        QStringLiteral("A policy approved with the old one ends too. Has %1 switched to the new one?").arg(name),
        QStringLiteral("End it"),
        QStringLiteral("The old certificate of %1 has ended.").arg(name),
        [id = a.id, fingerprint = a.certificates.front().fingerprint()](TrustEditor& e, const RenewalRound& round)
        {
            e.keepReleasesOf(id, round.releases);
            return e.drop(id, fingerprint);
        },
        true
    };
}

ApproverChange ApproverChange::revoke(const Account& a)
{
    const QString name = q(a.name());
    return
    {
        QStringLiteral("Revoke %1").arg(name),
        QStringLiteral("%1 may approve nothing any more, and the name is never used again.").arg(name),
        QStringLiteral("What %1 approved counts no longer: the policy and releases have to be approved again. %2")
            .arg(name, atTheLatest(a, base::Time::now()))
            .trimmed(),
        QStringLiteral("Revoke"),
        QStringLiteral("%1 is revoked.").arg(name),
        [id = a.id](TrustEditor& e, const RenewalRound& round)
        {
            e.forgetReleasesOf(id, round.releases);
            return e.revoke(id);
        },
        true
    };
}

ApproverChange ApproverChange::mode(ApprovalMode::Kind kind)
{
    const QString warning =
        kind == ApprovalMode::Kind::TwoPeople
            ? QStringLiteral("Terminals, remote desktop, and services and logs are taken away from everybody.")
        : kind == ApprovalMode::Kind::People
            ? QStringLiteral("The policy the server approved ends with this: a person has to approve it again.")
            : QString();
    const QString name = modeName(kind) + u'.';
    return
    {
        QStringLiteral("How much needs a person"),
        name,
        warning,
        QStringLiteral("Change"),
        name,
        [kind](TrustEditor& e, const RenewalRound&) -> std::string
        {
            const auto result = ApprovalMode::change(kind, e.file());

            for (const auto& [id, may] : result.may)
            {
                if (const std::string why = e.allow(id, may); !why.empty())
                {
                    return why;
                }
            }

            return e.twoPeople(result.needsTwo);
        },
        !warning.isEmpty()
    };
}

QString ApproverChange::modeName(ApprovalMode::Kind kind)
{
    switch (kind)
    {
    case ApprovalMode::Kind::Central:
        return QStringLiteral("The server approves");
    case ApprovalMode::Kind::TwoPeople:
        return QStringLiteral("The server approves, two people for code");
    case ApprovalMode::Kind::People:
        break;
    }

    return QStringLiteral("People only");
}

QString ApproverChange::kindName(Account::Kind kind)
{
    switch (kind)
    {
    case Account::Kind::Person:
        return QStringLiteral("Person");
    case Account::Kind::Service:
        return QStringLiteral("Service");
    case Account::Kind::Automation:
        break;
    }

    return QStringLiteral("Automation");
}

// The mode is what the rights come to. When none fits, they were changed one by one.
int ApproverChange::modeOf(const TrustFile& file)
{
    for (const auto kind : { ApprovalMode::Kind::Central, ApprovalMode::Kind::TwoPeople, ApprovalMode::Kind::People })
    {
        if (const auto result = ApprovalMode::change(kind, file);
            result.may.empty() && result.needsTwo == file.twoPersonActions)
        {
            return int(kind);
        }
    }

    return -1;
}

QString ApproverChange::waitsAs(Renewal::State s)
{
    switch (s)
    {
    case Renewal::State::Ready:
        return QStringLiteral("Renewal, proven");
    case Renewal::State::Granted:
        return QStringLiteral("Granted");
    case Renewal::State::NewAccount:
        return QStringLiteral("New account");
    case Renewal::State::Rival:
        return QStringLiteral("Another key waits under this name");
    case Renewal::State::Alone:
        return QStringLiteral("Renewal of automation");
    case Renewal::State::NoProof:
        break;
    }

    return QStringLiteral("Not proven");
}

QString ApproverChange::stateOf(const Account& a, base::TimePoint now)
{
    const auto left = a.until() - now;

    if (left <= left.zero())
    {
        return QStringLiteral("Ended");
    }

    if (left <= a.renewBefore())
    {
        return QStringLiteral("Ends in %1 days").arg(std::chrono::ceil<std::chrono::days>(left).count());
    }

    return a.certificates.size() > 1 ? QStringLiteral("Old and new both count") : QString();
}

QString ApproverChange::serverText(const QJsonObject& s)
{
    const QString account = s.value(u"account").toString();
    const QString problem = s.value(u"problem").toString();

    if (s.isEmpty())
    {
        return QStringLiteral("This server has no account and approves nothing.");
    }

    return problem.isEmpty() ? QStringLiteral("This server approves as %1.").arg(account)
                             : QStringLiteral("This server (%1) approves nothing: %2.").arg(account, problem);
}

QString ApproverChange::automationText(const QJsonObject& a)
{
    const QString account = a.value(u"account").toString();
    const QString problem = a.value(u"problem").toString();

    if (a.isEmpty())
    {
        return QStringLiteral("Every command needs a person.");
    }

    if (const QJsonObject object = a.value(u"stopped").toObject(); !object.isEmpty())
    {
        return QStringLiteral("Stopped by %1.")
            .arg(q(fleet::ApproverLabel::revealed(object.value(u"by").toString().toStdString())));
    }

    if (!problem.isEmpty())
    {
        return QStringLiteral("Automation (%1) approves nothing: %2.").arg(account, problem);
    }

    return QStringLiteral("AI clients with the right access key run commands as %1, on %2. In the last hour: %3 of %4.")
        .arg(account, a.value(u"machines").toArray().size() == 1
                          ? QStringLiteral("1 machine")
                          : QStringLiteral("%1 machines").arg(a.value(u"machines").toArray().size()))
        .arg(a.value(u"last_hour").toInt())
        .arg(a.value(u"per_hour").toInt());
}

QString ApproverChange::day(base::TimePoint t)
{
    return QLocale().toString(QtTime::fromStd(t).toLocalTime().date(), QLocale::ShortFormat);
}

QString ApproverChange::fingerprint(const std::string& hex)
{
    const QString whole = q(hex);
    QStringList lines;

    for (qsizetype at = 0; at < whole.size(); at += 32)
    {
        QStringList groups;

        for (qsizetype g = at; g < std::min(at + 32, whole.size()); g += 8)
        {
            groups << whole.mid(g, 8);
        }

        lines << groups.join(u' ');
    }

    return lines.join(u'\n');
}

std::vector<std::string> ApproverChange::possible(Account::Kind kind)
{
    return fleet::Rights::possible(kind);
}

std::vector<std::string> ApproverChange::usual(Account::Kind kind)
{
    return kind == Account::Kind::Service
               ? std::vector<std::string>{ Right::kPolicy, Right::kSoftware, Right::kSettings }
               : std::vector<std::string>();
}

} // namespace updraft::fleet_ui
