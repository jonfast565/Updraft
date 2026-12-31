#include "updraft/people_ui/NewKeyForm.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Secret.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/KeyFingerprint.h"

#include <QPointer>

#include <algorithm>

namespace updraft::fleet_ui
{

using certs::Renewal;
using keys::ApprovalKey;
using keys::KeyRing;
using keys::KnownFleet;

NewKeyForm::NewKeyForm(ConsoleCore* core, ApproversDesk* approvers, AccessKeysDesk* programs, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_approvers(approvers),
      m_programs(programs)
{
    connect(approvers, &ApproversDesk::changed, this, &NewKeyForm::changed);
    connect(programs, &AccessKeysDesk::changed, this, &NewKeyForm::changed);
    connect(core->session(), &SessionController::changed, this, &NewKeyForm::changed);
}

QStringList NewKeyForm::choices()
{
    return { tr("Me, to approve"), tr("Another person, to approve"), tr("The fleet server"), tr("A program") };
}

void NewKeyForm::begin()
{
    m_who = whyNotMe().isEmpty() ? Me : Somebody;
    m_refused.clear();
    m_name = QString::fromStdString(m_core->session()->lastUser()).toLower();

    if (!Account::validId(m_name.toStdString()))
    {
        m_name.clear();
    }

    emit changed();
    emit asked();
}

void NewKeyForm::setWho(int who)
{
    m_who = std::clamp(who, int(Me), int(Program));
    m_refused.clear();
    emit changed();
}

void NewKeyForm::setName(const QString& name)
{
    m_name = name;
    m_refused.clear();
    emit changed();
}

// One that has no certificate yet can be asked for again; it stays the same key.
QString NewKeyForm::whyNotMe() const
{
    const KeyRing& ring = KeyRing::shared();

    const auto active = ring.approver();
    if (active && KnownFleet::shared().holder(active->publicKey))
    {
        return tr("You have one. It renews by itself. If it was stolen, choose Lost or stolen.");
    }

    if (!ring.lasting())
    {
        return tr("This computer has no secret store, so no key can be saved.");
    }

    if (!m_core->client()->connected() || !m_core->session()->person())
    {
        return tr("Sign in to the fleet server first.");
    }

    const RoleGate* gate = m_core->session()->gate();

    return gate->may("operator") ? QString() : gate->why("operator");
}

QString NewKeyForm::waitingServer() const
{
    const QString waits = m_approvers->waitingOf(m_approvers->work()->approver());

    return waits.isEmpty() ? m_approvers->waitingOf(m_approvers->work()->automation()) : waits;
}

QString NewKeyForm::words() const
{
    switch (m_who)
    {
    case Me:
        return tr("The key is made and kept on this computer. It counts once somebody with the main key grants it.");
    case Somebody:
        return tr(
            "Their key is made on their own computer: in Updraft Fleet under Keys, New key…, or with updraftctl cert request NAME. Then it waits here to be granted.");
    case Server:
        return !waitingServer().isEmpty() ? tr("It has made its key, which waits to be granted.")
               : m_approvers->serverApproves()
                   ? tr("It has one. If that was stolen, choose Lost or stolen.")
                   : tr("The server makes its own key once its configuration names an approver.");
    default:
        return tr("An access key lets a program use this server in your name.");
    }
}

QString NewKeyForm::verb() const
{
    return m_who == Me                                     ? tr("Make key")
           : m_who == Server && !waitingServer().isEmpty() ? tr("Show it")
           : m_who == Program                              ? tr("Continue")
                                                           : tr("Done");
}

QString NewKeyForm::whyNot() const
{
    if (m_busy)
    {
        return tr("Waiting for the server.");
    }

    if (m_who == Program)
    {
        return m_programs->whyNotMake();
    }

    if (m_who != Me)
    {
        return {};
    }

    if (const QString why = whyNotMe(); !why.isEmpty())
    {
        return why;
    }

    return m_name.trimmed().isEmpty() ? tr("Give it a name.")
           : !nameProblem().isEmpty() ? tr("Something above is not right.")
                                      : QString();
}

QString NewKeyForm::nameProblem() const
{
    const std::string id = m_name.trimmed().toStdString();

    if (id.empty())
    {
        return {};
    }

    if (!Account::validId(id))
    {
        return tr("Use a-z, 0-9 and . _ -, starting with a letter or digit.");
    }

    const auto file = KnownFleet::shared().trust().file();

    return file && std::ranges::find(file->revoked, id) != file->revoked.end()
               ? tr("That name was revoked and is never used again.")
               : QString();
}

QString NewKeyForm::nameHint() const
{
    const auto file = KnownFleet::shared().trust().file();

    return file && file->find(m_name.trimmed().toStdString())
               ? tr("This name has a key already. Take it only if it is yours and you lost that key.")
               : tr("What the fleet calls you when you approve something.");
}

void NewKeyForm::go()
{
    if (!whyNot().isEmpty())
    {
        return;
    }

    if (m_who == Me)
    {
        return makeMine();
    }

    const QString waits = m_who == Server ? waitingServer() : QString();

    emit finished();

    if (!waits.isEmpty())
    {
        emit requestWanted(waits);
    }

    if (m_who == Program)
    {
        m_programs->start();
    }
}

void NewKeyForm::close()
{
    ++m_turn;
    m_busy = false;
    m_refused.clear();
    emit changed();
}

// The one that waits already, so that a request on its way stays good; else a new one.
std::string NewKeyForm::ownKey(std::string* why) const
{
    KeyRing& ring = KeyRing::shared();

    if (const auto waits = ring.next() ? ring.next() : ring.approver())
    {
        const auto secret = ring.secretOf(waits->publicKey);
        *why = secret.error;

        return secret.ok() ? secret.key : std::string();
    }

    const auto pair = base::Crypto::generateKeyPair();

    return ring.add(pair.secretKey, why) ? pair.secretKey : std::string();
}

void NewKeyForm::makeMine()
{
    std::string why;
    std::string key = ownKey(&why);

    emit ringChanged();

    if (key.empty())
    {
        m_refused = QString::fromStdString(why);
        return emit changed();
    }

    const QString print = QString::fromStdString(KeyFingerprint::of(ApprovalKey::publicKeyOf(key)));
    const std::string request = Renewal::make(m_name.trimmed().toStdString(), key, {});

    base::Secret::wipe(key);
    leave(print, request);
}

void NewKeyForm::leave(const QString& fingerprint, const std::string& request)
{
    m_busy = true;
    m_refused.clear();
    emit changed();

    auto done = [this, self = QPointer(this), turn = m_turn, fingerprint](int status, const QJsonObject& answer)
    {
        if (!self || turn != m_turn)
        {
            return;
        }

        m_busy = false;

        if (status != 200)
        {
            m_refused = ServerReason::text(status, answer.value(u"message").toString());
            return emit changed();
        }

        emit changed();
        emit finished();
        emit made(fingerprint);
    };

    m_core->client()->request("POST", QStringLiteral("/admin/requests"),
                              QByteArray::fromStdString(base::Json().set("request", request).dump()), std::move(done));
}

} // namespace updraft::fleet_ui
