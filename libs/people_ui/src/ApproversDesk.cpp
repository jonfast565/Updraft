#include "updraft/people_ui/ApproversDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/base/Fs.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/qt_convert/QtJson.h"

#include "approvers/ApproverRows.h"
#include "approvers/ChosenApprover.h"
#include "approvers/ListCheck.h"

#include <QFileDialog>
#include <QPointer>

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

QString pick(bool save)
{
    const QString filter = QStringLiteral("Updraft (*.json)");

    return save ? QFileDialog::getSaveFileName(nullptr, ApproversDesk::tr("Save requests"),
                                               QStringLiteral("requests.json"), filter)
                : QFileDialog::getOpenFileName(nullptr, ApproversDesk::tr("Open answer"), {}, filter);
}

}

QString ApproversDesk::q(const std::string& s)
{
    return QString::fromStdString(s);
}

ApproversDesk::ApproversDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_work(core->client()),
      m_list({ "group", "text", "line", "tone" }),
      m_check(std::make_unique<ListCheck>(m_work)),
      m_chosen(std::make_unique<ChosenApprover>(core, m_work, *m_check, m_reach)),
      m_pick(pick)
{
    connect(&m_work, &ApprovalsDesk::changed, this, &ApproversDesk::show);
    connect(&m_work, &ApprovalsDesk::said, core, &ConsoleCore::showNotice);
    connect(&m_work, &ApprovalsDesk::trustTaken, core->fleetTrust(), &FleetTrust::refresh);
    connect(core->fleetTrust(), &FleetTrust::changed, this, &ApproversDesk::show);

    const auto onMachinesChanged = [this]
    {
        if (m_work.round())
        {
            show();
        }
    };

    connect(core->client(), &QtFleetClient::machinesChanged, this, onMachinesChanged);
    connect(&m_rights, &RightsForm::wanted, this, &ApproversDesk::ask);
}

void ApproversDesk::empty()
{
    m_mode.reset();
    m_chosen->setKey(ChosenApprover::kFleet);
    m_root.close();
    m_work.forget();
}

// Only what TrustReach reads goes there: a fleet can be large, and this runs with each change of its list.
void ApproversDesk::measure()
{
    base::Json machines = base::Json::Array{};

    for (const QJsonValue& v : m_core->client()->machines())
    {
        const QJsonObject object = v.toObject();
        base::Json one;

        for (const char* key : { "id", "label", "hostname", "last_seen" })
        {
            one.set(key, object.value(QLatin1StringView(key)).toString().toStdString());
        }

        one.set("trust", QtJson::fromQt(object.value(u"trust").toObject()));
        machines.push(std::move(one));
    }

    m_reach = m_work.file() ? fleet::TrustReach::of(machines, m_work.file()->serial) : fleet::TrustReach();
}

int ApproversDesk::state() const
{
    if (!m_work.round())
    {
        return m_work.problem().isEmpty() ? Loading : Failed;
    }

    return Shown;
}

void ApproversDesk::setChosen(const QString& key)
{
    m_chosen->setKey(key);
    m_mode.reset();
    look();
}

int ApproversDesk::aboutTone() const
{
    const int row = m_list.rowOf(m_chosen->key());

    return row < 0 ? int(Tone::Neutral) : m_list.rows()[row].value("tone").toInt();
}

QString ApproversDesk::whyNot() const
{
    if (!m_work.round())
    {
        return m_work.problem().isEmpty() ? tr("The list is not loaded.") : m_work.problem();
    }

    return KnownFleet::shared().root() ? QString() : tr("Choose the root certificate under Keys first.");
}

// While it still waits, whoever runs the server reads it out.
QString ApproversDesk::listedKey(const QJsonObject& account) const
{
    const std::string key = account.value(u"fingerprint").toString().toStdString();

    return m_check->vouched() && m_work.file() && m_work.file()->holder(key) ? ApproverChange::fingerprint(key)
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
    return m_chosen->request() && m_work.file() && m_work.file()->find(m_chosen->request()->account()) ? tr("Renew…")
                                                                                                       : tr("Grant…");
}

QString ApproversDesk::whyNotGrant() const
{
    if (const QString why = whyNot(); !why.isEmpty())
    {
        return why;
    }

    return m_chosen->request() && m_chosen->requestState() == Renewal::State::Granted ? tr("It is granted.")
                                                                                      : QString();
}

QString ApproversDesk::whyNotDrop() const
{
    if (const QString why = whyNot(); !why.isEmpty())
    {
        return why;
    }

    return m_chosen->account() && m_chosen->account()->certificates.size() < 2 ? tr("It has one certificate.")
                                                                               : QString();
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

// A list this computer can't vouch for is said once more where the main key is asked for.
void ApproversDesk::ask(ApproverChange change)
{
    if (!m_check->vouched())
    {
        change.warning = change.warning.isEmpty() ? m_check->doubt() : m_check->doubt() + u' ' + change.warning;
    }

    auto peer = [this, change](const std::string& root)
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
            m_work.change(root, change.lasting ? change.lasting(m_root.shorter()) : change.edit, change.done, then);
        }
        else
        {
            m_work.renewAll(root, then);
        }
    };

    m_root.ask(change, std::move(peer));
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
    if (!m_chosen->request() || !whyNotGrant().isEmpty())
    {
        return;
    }

    const TrustFile file = m_work.file().value_or(TrustFile());
    const Account* there = file.find(m_chosen->request()->account());

    offerMachines();

    if (!there)
    {
        m_rights.begin(*m_chosen->request(), file);

        const QJsonObject automation = m_work.automation();
        const QString wants = q(m_chosen->request()->fingerprint());
        if (wants == automation.value(u"fingerprint").toString() ||
            wants == automation.value(u"next")[u"fingerprint"].toString())
        {
            m_rights.setKind(int(Account::Kind::Automation)); // as anything else it approves nothing
        }

        return;
    }

    ask(ApproverChange::renew(*m_chosen->request(), *there, m_chosen->requestState(), m_check->vouched()));
}

// Its first key, or the one that takes the place of what it has.
QString ApproversDesk::waitingOf(const QJsonObject& account) const
{
    if (!m_work.round())
    {
        return {};
    }

    const QString first = account.value(u"fingerprint").toString();
    const QString next = account.value(u"next")[u"fingerprint"].toString();
    for (const Renewal& request : m_work.round()->requests)
    {
        const QString print = q(request.fingerprint());
        if (print == first || print == next)
        {
            return print;
        }
    }

    return {};
}

void ApproversDesk::turnDown()
{
    if (m_chosen->request())
    {
        m_work.withdraw(m_chosen->request()->fingerprint());
    }
}

void ApproversDesk::changeRights()
{
    if (!m_chosen->account() || !whyNot().isEmpty())
    {
        return;
    }

    offerMachines();
    m_rights.begin(*m_chosen->account(), m_work.file().value_or(TrustFile()));
}

void ApproversDesk::offerMachines()
{
    const auto body = [this](const QString& id)
    {
        return m_core->joinDesk()->doubt(id);
    };

    m_rights.offer(m_core->client()->machines(), body, m_core->client()->server().host());
}

void ApproversDesk::dropOld()
{
    if (m_chosen->account() && whyNotDrop().isEmpty())
    {
        ask(ApproverChange::dropOld(*m_chosen->account()));
    }
}

void ApproversDesk::revoke()
{
    if (m_chosen->account() && whyNot().isEmpty())
    {
        ask(ApproverChange::revoke(*m_chosen->account()));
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

    return std::ranges::find(gone, id) == gone.end() ? QString() : tr("That name was revoked and is never used again.");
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

ApproversDesk::~ApproversDesk() = default;

void ApproversDesk::show()
{
    m_check->look();
    measure();
    m_list.put(ApproverRows(m_work, *m_check, m_reach).all());
    look();
}

void ApproversDesk::look()
{
    m_chosen->look();
    emit changed();
}

QString ApproversDesk::chosen() const
{
    return m_chosen->key();
}

QString ApproversDesk::doubt() const
{
    return m_check->doubt();
}

int ApproversDesk::kind() const
{
    return m_chosen->kind();
}

QString ApproversDesk::name() const
{
    return m_chosen->name();
}

QString ApproversDesk::about() const
{
    return m_chosen->about();
}

QString ApproversDesk::advice() const
{
    return m_chosen->advice();
}

QString ApproversDesk::moreLate() const
{
    return m_chosen->moreLate();
}

RowsModel* ApproversDesk::facts()
{
    return m_chosen->facts();
}

RowsModel* ApproversDesk::late()
{
    return m_chosen->late();
}

} // namespace updraft::fleet_ui
