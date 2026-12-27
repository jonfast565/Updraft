#include "updraft/fleet_ui/ApproversDesk.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/certs/ReadOut.h"
#include "updraft/fleet_ui/FleetTrust.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/PushAgain.h"
#include "updraft/fleet_ui/ServerReason.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/qt_convert/QtJson.h"

#include <QFileDialog>

#include <algorithm>

namespace updraft::fleet_ui
{

using base::Time;
using certs::Renewal;
using certs::RenewalRound;
using fleet::ApprovalMode;
using keys::KnownFleet;
using ui_style::Tone;

namespace
{

const QString kFleet = QStringLiteral("fleet"), kTrust = QStringLiteral("trust");
constexpr std::size_t kMostLate = 50; // shown; the figure says how many there are

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

QString pick(bool save)
{
    const QString filter = QStringLiteral("Updraft (*.json)");
    return save ? QFileDialog::getSaveFileName(nullptr, ApproversDesk::tr("Save requests"),
                                               QStringLiteral("requests.json"), filter)
                : QFileDialog::getOpenFileName(nullptr, ApproversDesk::tr("Open answer"), {}, filter);
}

}

ApproversDesk::ApproversDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_work(core->client()),
      m_list({ "group", "text", "line", "tone" }),
      m_facts({ "name", "value" }),
      m_late({ "name", "line" }),
      m_pick(pick),
      m_chosen(kFleet)
{
    connect(&m_work, &ApprovalsDesk::changed, this, &ApproversDesk::show);
    connect(&m_work, &ApprovalsDesk::said, core, &ConsoleCore::showNotice);
    connect(&m_work, &ApprovalsDesk::trustTaken, core->fleetTrust(), &FleetTrust::refresh);
    connect(core->fleetTrust(), &FleetTrust::changed, this, &ApproversDesk::show);
    connect(core->client(), &QtFleetClient::machinesChanged, this,
            [this]
            {
                if (m_work.round())
                {
                    show();
                }
            });
    connect(&m_rights, &RightsForm::wanted, this, &ApproversDesk::ask);
}

void ApproversDesk::empty()
{
    m_search.clear();
    m_mode.reset();
    m_chosen = kFleet;
    m_root.close();
    m_work.forget();
}

// ---- the list

// Whether the root chosen on this computer approved what the server handed out. Nothing it says about anybody counts before that.
void ApproversDesk::check()
{
    m_doubt.clear();

    if (!m_work.round() || m_work.round()->json.empty())
    {
        return;
    }

    if (!m_work.file())
    {
        m_doubt = tr("The server's trust file can't be read: %1").arg(ServerReason::text(400, m_work.problem()));
        return;
    }

    const RenewalRound& r = *m_work.round();
    Trust known = KnownFleet::shared().trust();
    std::string why;
    if (!KnownFleet::shared().root())
    {
        m_doubt = tr("Not checked: no root certificate is chosen on this computer.");
    }
    else if (known.take(r.json, r.signature, &why, r.roots) == Trust::Taken::Refused)
    {
        m_doubt =
            tr("The root chosen on this computer did not vouch for this list: %1").arg(ServerReason::text(400, q(why)));
    }
    else if (known.json() != r.json)
    {
        m_doubt = tr("The server's list is older than the one on this computer. Check why.");
    }
}

// Only what TrustReach reads goes there: a fleet can be large, and this runs with each change of its list.
void ApproversDesk::measure()
{
    base::Json machines = base::Json::Array{};

    for (const QJsonValue& v : m_core->client()->machines())
    {
        const QJsonObject m = v.toObject();
        base::Json one;

        for (const char* key : { "id", "label", "hostname", "last_seen" })
        {
            one.set(key, m.value(QLatin1StringView(key)).toString().toStdString());
        }

        one.set("trust", QtJson::fromQt(m.value(u"trust").toObject()));
        machines.push(std::move(one));
    }

    m_reach = m_work.file() ? fleet::TrustReach::of(machines, m_work.file()->serial) : fleet::TrustReach();
}

void ApproversDesk::show()
{
    check();
    measure();
    QList<QVariantMap> rows;
    const auto add = [&](const QString& key, const QString& group, const QString& text, const QString& line,
                         Tone tone = Tone::Neutral)
    {
        if (m_search.isEmpty() || text.contains(m_search.trimmed(), Qt::CaseInsensitive) ||
            line.contains(m_search.trimmed(), Qt::CaseInsensitive))
        {
            rows << QVariantMap
            {
                {
                    "key",
                    key
                },
                {
                    "group",
                    group
                },
                {
                    "text",
                    text
                },
                {
                    "line",
                    line
                },
                {
                    "tone",
                    int(tone)
                }
            };
        }
    };

    if (m_work.round())
    {
        const int at = present();
        if (m_search.isEmpty())
        {
            add(kFleet, tr("Fleet"), tr("Everyday work"),
                at >= 0         ? modes()[at]
                : m_work.file() ? tr("Set one by one")
                                : tr("No trust file yet"));
        }

        if (m_work.file())
        {
            add(kTrust, tr("Fleet"), tr("Trust file"), q(m_reach.text()),
                m_reach.late.empty() ? Tone::Neutral : Tone::Warning);
        }

        const auto states = m_work.states();
        for (int i = 0; i < states.size(); ++i)
        {
            const Renewal& one = m_work.round()->requests[std::size_t(i)];
            const QString waits = waitsAs(states[i]);
            add(QStringLiteral("ask:") + q(one.fingerprint()), tr("Waiting"), q(one.account()), waits,
                (proven(states[i]) && m_doubt.isEmpty()) || states[i] == Renewal::State::NewAccount ? Tone::Neutral
                                                                                                    : Tone::Warning);
        }

        for (const auto kind : { Account::Kind::Person, Account::Kind::Service, Account::Kind::Automation })
        {
            for (const Account& a : m_work.file() ? m_work.file()->accounts : std::vector<Account>())
            {
                if (a.kind != kind)
                {
                    continue;
                }

                const QString state = ApproverChange::stateOf(a, Time::now());
                const bool ends = a.until() - Time::now() <= a.renewBefore();
                add(QStringLiteral("id:") + q(a.id),
                    kind == Account::Kind::Person    ? tr("People")
                    : kind == Account::Kind::Service ? tr("Services")
                                                     : tr("Automation"),
                    q(a.name()),
                    !state.isEmpty() ? state
                    : a.may.empty()  ? tr("Nothing")
                                     : FleetTrust::mayText(a),
                    ends ? Tone::Warning : Tone::Neutral);
            }
        }
    }

    m_list.put(rows);
    look();
}

int ApproversDesk::state() const
{
    if (!m_work.round())
    {
        return m_work.problem().isEmpty() ? Loading : Failed;
    }

    return m_list.count() > 0 ? Shown : NoMatch;
}

void ApproversDesk::setSearch(const QString& s)
{
    m_search = s;
    show();
}

void ApproversDesk::setChosen(const QString& key)
{
    m_chosen = key;
    m_mode.reset();
    look();
}

// ---- what is chosen

void ApproversDesk::look()
{
    m_request.reset();
    m_account.reset();
    const std::string of = m_chosen.section(u':', 1).toStdString();

    if (m_chosen.startsWith(u"ask:") && m_work.round())
    {
        for (const Renewal& r : m_work.round()->requests)
        {
            if (r.fingerprint() == of)
            {
                m_request = r;
            }
        }
    }

    if (m_chosen.startsWith(u"id:") && m_work.file())
    {
        if (const Account* a = m_work.file()->find(of))
        {
            m_account = *a;
        }
    }

    const bool trust = m_chosen == kTrust && m_work.file();

    if (!m_request && !m_account && !trust && m_work.round())
    {
        m_chosen = kFleet; // it is gone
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

    emit changed();
}

void ApproversDesk::put(const QList<QPair<QString, QString>>& facts)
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
void ApproversDesk::putRequest()
{
    put(
    {
        { tr("Account"), q(m_request->account()) },
        { tr("Key ends in"), q(certs::ReadOut::tail(m_request->fingerprint())) }
    });
}

void ApproversDesk::putReach()
{
    const auto number = [](std::size_t n)
    {
        return QString::number(n);
    };

    QList<QPair<QString, QString>> facts
    {
        {
            tr("Number"),
            QString::number(m_work.file()->serial)
        },
        {
            tr("Approved"),
            ApproverChange::day(m_work.file()->issued)
        },
        {
            tr("Have it"),
            number(m_reach.have)
        }
    };

    if (!m_reach.late.empty())
    {
        facts << qMakePair(tr("Behind"), number(m_reach.late.size()));
    }

    if (m_reach.silent > 0)
    {
        facts << qMakePair(tr("Don't say"), number(m_reach.silent));
    }

    put(facts);
    QList<QVariantMap> rows;

    for (const auto& l : m_reach.late)
    {
        if (std::size_t(rows.size()) == kMostLate)
        {
            break;
        }

        const QDateTime seen = QDateTime::fromString(q(l.lastSeen), Qt::ISODate);
        rows << QVariantMap
        {
            {
                "key",
                q(l.machine)
            },
            {
                "name",
                q(l.name)
            },
            {
                "line",
                q(l.text()) +
                    (seen.isValid()
                         ? tr(", seen %1")
                               .arg(MachinesModel::relativeTime(seen, QDateTime::currentDateTimeUtc()).toLower())
                         : QString())
            }
        };
    }

    m_late.put(rows);
}

QString ApproversDesk::moreLate() const
{
    return m_chosen == kTrust && m_reach.late.size() > kMostLate
               ? tr("And %1 more.").arg(m_reach.late.size() - kMostLate)
               : QString();
}

int ApproversDesk::kind() const
{
    return m_request ? Request : m_account ? Approver : m_chosen == kTrust ? Reach : Fleet;
}

void ApproversDesk::putApprover()
{
    const Account& a = *m_account;
    QList<QPair<QString, QString>> facts;

    if (a.name() != a.id)
    {
        facts << qMakePair(tr("Account"), q(a.id));
    }

    facts << qMakePair(tr("May"), a.may.empty() ? tr("Nothing") : FleetTrust::mayText(a))
          << qMakePair(tr("Machines"), a.allMachines
                                           ? tr("All")
                                           : PushAgain::whom({ false, {}, a.machines }, m_core->client()->machines()));

    for (const AccountCertificate& c : a.certificates)
    {
        facts << qMakePair(a.certificates.size() < 2       ? tr("Certificate")
                           : &c == &a.certificates.front() ? tr("Old certificate")
                                                           : tr("New certificate"),
                           tr("Until %1").arg(ApproverChange::day(c.until)) + u'\n' +
                               ApproverChange::fingerprint(c.fingerprint()));
    }

    put(facts);
}

Renewal::State ApproversDesk::requestState() const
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

// The proof counts only against a list that the chosen root vouched for: otherwise the server may have made up both.
bool ApproversDesk::proven(Renewal::State s)
{
    return s == Renewal::State::Ready || s == Renewal::State::Alone;
}

QString ApproversDesk::waitsAs(Renewal::State s) const
{
    return proven(s) && !m_doubt.isEmpty() ? tr("Renewal, not checked") : ApproverChange::waitsAs(s);
}

QString ApproversDesk::name() const
{
    return m_request         ? q(m_request->account())
           : m_account       ? q(m_account->name())
           : kind() == Reach ? tr("Trust file")
                             : tr("Everyday work");
}

QString ApproversDesk::about() const
{
    if (m_request)
    {
        return waitsAs(requestState());
    }

    if (kind() == Reach)
    {
        return q(m_reach.text());
    }

    if (!m_account)
    {
        return {};
    }

    const QString state = ApproverChange::stateOf(*m_account, Time::now()),
                  kind = ApproverChange::kindName(m_account->kind);
    return state.isEmpty() ? kind : tr("%1 · %2").arg(kind, state);
}

int ApproversDesk::aboutTone() const
{
    const int row = m_list.rowOf(m_chosen);
    return row < 0 ? int(Tone::Neutral) : m_list.rows()[row].value("tone").toInt();
}

QString ApproversDesk::advice() const
{
    if (kind() == Reach)
    {
        return m_reach.late.empty() ? QString()
                                    : tr("They still trust keys that were revoked since, until the certificates end.");
    }

    if (!m_request)
    {
        return {};
    }

    if (proven(requestState()) && !m_doubt.isEmpty())
    {
        return tr("The server says so. Have whoever asked read out the fingerprint.");
    }

    switch (requestState())
    {
    case Renewal::State::Ready:
        return tr("Approved with the key the account has now.");
    case Renewal::State::Alone:
        return tr("Approved with the key it has now. Renew it only if it is still needed.");
    case Renewal::State::Granted:
        return tr("Its certificate is listed.");
    case Renewal::State::Rival:
        return tr("One may use a stolen key. Have whoever asked read out the fingerprint, by phone for example.");
    case Renewal::State::NewAccount:
    case Renewal::State::NoProof:
        break;
    }

    return tr("Nothing proves who asked. Have them read out the fingerprint, by phone for example.");
}

// ---- what can be done, and why not

QString ApproversDesk::whyNot() const
{
    if (!m_work.round())
    {
        return m_work.problem().isEmpty() ? tr("The list is not loaded.") : m_work.problem();
    }

    return KnownFleet::shared().root() ? QString() : tr("Choose the root certificate in Settings first.");
}

// While it still waits, whoever runs the server reads it out.
QString ApproversDesk::listedKey(const QJsonObject& account) const
{
    const std::string key = account.value(u"fingerprint").toString().toStdString();
    return m_doubt.isEmpty() && m_work.file() && m_work.file()->holder(key) ? ApproverChange::fingerprint(key)
                                                                            : QString();
}

QString ApproversDesk::serverKey() const
{
    return listedKey(m_work.approver());
}

QString ApproversDesk::automationKey() const
{
    return listedKey(m_work.automation());
}

QString ApproversDesk::whyNotResume() const
{
    return m_core->session()->gate()->may("admin") ? QString() : m_core->session()->gate()->why("admin");
}

QString ApproversDesk::renewText() const
{
    return m_work.ready() > 0 ? tr("Renew all (%1)…").arg(m_work.ready()) : tr("Renew all…");
}

QString ApproversDesk::whyNotRenew() const
{
    if (const QString why = whyNot(); !why.isEmpty())
    {
        return why;
    }

    return m_work.ready() > 0 ? QString() : tr("No proven renewal waits.");
}

QString ApproversDesk::grantText() const
{
    return m_request && m_work.file() && m_work.file()->find(m_request->account()) ? tr("Renew…") : tr("Grant…");
}

QString ApproversDesk::whyNotGrant() const
{
    if (const QString why = whyNot(); !why.isEmpty())
    {
        return why;
    }

    return m_request && requestState() == Renewal::State::Granted ? tr("It is granted.") : QString();
}

QString ApproversDesk::whyNotDrop() const
{
    if (const QString why = whyNot(); !why.isEmpty())
    {
        return why;
    }

    return m_account && m_account->certificates.size() < 2 ? tr("It has one certificate.") : QString();
}

QStringList ApproversDesk::modes()
{
    QStringList out;

    for (const auto kind : { ApprovalMode::Kind::Central, ApprovalMode::Kind::TwoPeople, ApprovalMode::Kind::People })
    {
        out << ApproverChange::modeName(kind);
    }

    return out;
}

void ApproversDesk::setMode(int at)
{
    m_mode = at == present() ? std::nullopt : std::optional(at);
    emit changed();
}

QString ApproversDesk::whyNotMode() const
{
    if (const QString why = whyNot(); !why.isEmpty())
    {
        return why;
    }

    if (!m_work.file())
    {
        return tr("There is no trust file yet.");
    }

    return m_mode ? QString() : tr("Nothing is different.");
}

// ---- doing it

// A list this computer can't vouch for is said once more where the root's key is asked for.
void ApproversDesk::ask(ApproverChange change)
{
    if (!m_doubt.isEmpty())
    {
        change.warning = change.warning.isEmpty() ? m_doubt : m_doubt + u' ' + change.warning;
    }

    m_root.ask(change,
               [this, change](const std::string& root)
               {
                   const auto then = [self = QPointer(this)](bool ok)
                   {
                       if (self && ok)
                       {
                           self->m_mode.reset();
                           self->look();
                       }
                   };

                   if (change.edit)
                   {
                       m_work.change(root, change.lasting ? change.lasting(m_root.shorter()) : change.edit, change.done,
                                     then);
                   }
                   else
                   {
                       m_work.renewAll(root, then);
                   }
               });
}

void ApproversDesk::renewAll()
{
    if (whyNotRenew().isEmpty())
    {
        ask(ApproverChange::renewAll(m_work));
    }
}

void ApproversDesk::grant()
{
    if (!m_request || !whyNotGrant().isEmpty())
    {
        return;
    }

    const TrustFile file = m_work.file().value_or(TrustFile());
    const Account* there = file.find(m_request->account());
    offerMachines();

    if (!there)
    {
        m_rights.begin(*m_request, file);

        const QJsonObject a = m_work.automation();
        const QString wants = q(m_request->fingerprint());
        if (wants == a.value(u"fingerprint").toString() || wants == a.value(u"next")[u"fingerprint"].toString())
        {
            m_rights.setKind(int(Account::Kind::Automation)); // as anything else it approves nothing
        }

        return;
    }

    ask(ApproverChange::renew(*m_request, *there, requestState(), m_doubt.isEmpty()));
}

void ApproversDesk::turnDown()
{
    if (m_request)
    {
        m_work.withdraw(m_request->fingerprint());
    }
}

void ApproversDesk::changeRights()
{
    if (!m_account || !whyNot().isEmpty())
    {
        return;
    }

    offerMachines();
    m_rights.begin(*m_account, m_work.file().value_or(TrustFile()));
}

void ApproversDesk::offerMachines()
{
    m_rights.offer(
        m_core->client()->machines(),
        [this](const QString& id)
        {
            return m_core->joinDesk()->doubt(id);
        },
        m_core->client()->server().host());
}

void ApproversDesk::dropOld()
{
    if (m_account && whyNotDrop().isEmpty())
    {
        ask(ApproverChange::dropOld(*m_account));
    }
}

void ApproversDesk::revoke()
{
    if (m_account && whyNot().isEmpty())
    {
        ask(ApproverChange::revoke(*m_account));
    }
}

void ApproversDesk::changeMode()
{
    if (whyNotMode().isEmpty())
    {
        ask(ApproverChange::mode(ApprovalMode::Kind(*m_mode)));
    }
}

void ApproversDesk::askNewName()
{
    m_forAutomation = false;
    m_newName = m_work.approver().value(u"account").toString() + QStringLiteral("-2");
    emit changed();
    emit newNameAsked();
}

void ApproversDesk::askNewAutomationName()
{
    m_forAutomation = true;
    m_newName = m_work.automation().value(u"account").toString() + QStringLiteral("-2");
    emit changed();
    emit newNameAsked();
}

QString ApproversDesk::newNameProblem() const
{
    const std::string id = m_newName.trimmed().toStdString();

    if (id.empty())
    {
        return tr("Give it a name.");
    }

    if (!Account::validId(id))
    {
        return tr("Use a-z, 0-9 and . _ -, starting with a letter or digit.");
    }

    if (!m_work.file())
    {
        return {};
    }

    if (m_work.file()->find(id))
    {
        return tr("That name is taken.");
    }

    const auto& gone = m_work.file()->revoked;
    return std::find(gone.begin(), gone.end(), id) == gone.end() ? QString()
                                                                 : tr("That name was revoked and is never used again.");
}

void ApproversDesk::replaceServer()
{
    if (!newNameProblem().isEmpty())
    {
        return;
    }

    const std::string name = m_newName.trimmed().toStdString();
    m_forAutomation ? m_work.replaceAutomation(name) : m_work.replaceServer(name);
}

// ---- a root on another computer

void ApproversDesk::saveRequests()
{
    const QString file = m_work.round() ? m_pick(true) : QString();

    if (file.isEmpty())
    {
        return;
    }

    std::string why;
    const bool ok = base::Fs::writeFileAtomic(file.toStdString(), m_work.round()->toJson().dump() + "\n",
                                              base::Fs::Access::KeepOrShared, &why);
    m_core->showNotice(ok ? tr("Saved. On the computer with the root: updraftctl cert renew --round FILE --out ANSWER")
                          : ServerReason::text(400, q(why)),
                       ok ? Tone::Success : Tone::Danger);
}

void ApproversDesk::openAnswer()
{
    const QString file = m_pick(false);

    if (file.isEmpty())
    {
        return;
    }

    std::string why;
    const auto text = base::Fs::readFile(file.toStdString(), RenewalRound::kMaxBytes, &why);

    if (!text)
    {
        return m_core->showNotice(ServerReason::text(400, q(why)), Tone::Danger);
    }

    m_work.publishAnswer(QByteArray::fromStdString(*text));
}

} // namespace updraft::fleet_ui
