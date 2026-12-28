#include "updraft/fleet_ui/CertificateKeeper.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/ApprovalMode.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet_ui/FleetEvents.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/Signatures.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyFile.h"

#include <QPointer>

#include <algorithm>

namespace updraft::fleet_ui
{

using base::Json;
using base::Time;
using base::TimePoint;
using certs::Renewal;
using keys::KeyRing;
using keys::KnownFleet;

QString CertificateKeeper::q(const std::string& s)
{
    return QString::fromStdString(s);
}

CertificateKeeper::CertificateKeeper(QtFleetClient* client, ApprovalsDesk* desk, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_desk(desk)
{
    const auto onTimeout = [this]
    {
        look(Time::now());
    };

    connect(&m_timer, &QTimer::timeout, this, onTimeout);

    const auto onConnectionChanged = [this](bool ok)
    {
        m_left.clear(); // maybe another server

        if (ok)
        {
            look(Time::now());
        }
    };

    connect(client, &QtFleetClient::connectionChanged, this, onConnectionChanged);
    m_timer.start(std::chrono::hours(1));
}

QString CertificateKeeper::Due::text(TimePoint now) const
{
    const auto left = std::chrono::ceil<std::chrono::days>(until - now).count();
    const QString when = ended(now)  ? QStringLiteral("has ended")
                         : left == 1 ? QStringLiteral("ends within a day")
                                     : QStringLiteral("ends in %1 days").arg(left);

    if (kind == Kind::Root)
    {
        return QStringLiteral("The root certificate %1.").arg(when);
    }

    if (kind == Kind::Policy)
    {
        return QStringLiteral(
                   "The policy %1, with the certificate of %2. Approve it again: updraftctl policy approve-again.")
            .arg(when, what);
    }

    if (kind == Kind::Expiry)
    {
        return QStringLiteral(
                   "The policy %1. Machines then install nothing new. Approve it again: updraftctl policy approve-again.")
            .arg(when);
    }

    return QStringLiteral("The certificate of %1 %2.").arg(what, when);
}

std::optional<CertificateKeeper::Due> CertificateKeeper::expiry(const std::string& policy, TimePoint now)
{
    const auto until = Time::parseIso(Json::parse(policy).value_or(Json())["expires"].asString());

    if (!until || !publish::PolicyEditor::renewalDue(policy, now))
    {
        return std::nullopt;
    }

    return Due{ QStringLiteral("expiry"), {}, *until, Due::Kind::Expiry };
}

std::optional<CertificateKeeper::Due> CertificateKeeper::later(std::optional<Due> last, const Account& account,
                                                               const std::string& key)
{
    for (const AccountCertificate& certificate : account.certificates)
    {
        if (certificate.fingerprint() == key && (!last || certificate.until > last->until))
        {
            last = Due{ QStringLiteral("policy:") + q(key), q(account.name()), certificate.until, Due::Kind::Policy };
        }
    }

    return last;
}

QList<CertificateKeeper::Due> CertificateKeeper::policyDue(const TrustFile& file, const std::string& policy,
                                                           const std::string& signature, TimePoint now)
{
    // A fleet server approves its policy again by itself; a person's has to be approved again by a person.
    QList<Due> out;
    const auto signatures = policy.empty() ? std::nullopt : Signatures::parse(signature, nullptr);
    std::optional<Due> last;
    bool byServer = false;

    for (const Signature& one : signatures ? signatures->list : std::vector<Signature>{})
    {
        const Account* account = file.holder(one.key);

        if (!account)
        {
            continue;
        }

        if (fleet::ApprovalMode::fleetServer(*account))
        {
            byServer = true;
            continue;
        }

        last = later(last, *account, one.key);
    }

    if (last && last->until <= now + AccountCertificate::kRenewBefore)
    {
        out << *last;
    }

    if (const auto expires = byServer ? std::nullopt : expiry(policy, now))
    {
        out << *expires;
    }

    return out;
}

QList<CertificateKeeper::Due> CertificateKeeper::find(const Trust& trust, TimePoint rootUntil,
                                                      const std::string& policy, const std::string& signature,
                                                      TimePoint now)
{
    QList<Due> out;
    const auto& file = trust.file();

    if (rootUntil != TimePoint{} && rootUntil <= now + kRootBefore)
    {
        out << Due
        {
            QStringLiteral("root"),
            {},
            rootUntil,
            Due::Kind::Root
        };
    }

    if (!file)
    {
        return out;
    }

    for (const Account& account : file->accounts)
    {
        if (!account.may.empty() && account.until() <= now + account.renewBefore())
        {
            out << Due
            {
                QStringLiteral("account:") + q(account.id), q(account.name()), account.until(), Due::Kind::Account
            };
        }
    }

    out << policyDue(*file, policy, signature, now);

    const auto byUntil = [](const Due& a, const Due& b)
    {
        return a.until < b.until;
    };

    std::ranges::stable_sort(out, byUntil);
    return out;
}

void CertificateKeeper::look(TimePoint now)
{
    emit looked();

    const auto root = KnownFleet::shared().root();
    const std::string at = m_policy ? m_policy() : std::string();
    const auto policy = at.empty() ? std::nullopt : publish::PolicyFile::read(at, nullptr);

    m_due = find(KnownFleet::shared().trust(), root ? root->until() : TimePoint{},
                 policy ? policy->json : std::string(), policy ? policy->signature : std::string(), now);

    if (m_client->connected())
    {
        tell(now); // while the window is being made nobody listens yet, and each is told once
    }

    emit dueChanged();
    askForMine(now);
    renewWithSavedRoot();
}

void CertificateKeeper::tell(TimePoint now)
{
    for (const Due& d : m_due)
    {
        const bool urgent = d.urgent(now);
        const QString once =
            d.id + QString::number(d.until.time_since_epoch().count()) + (urgent ? QStringLiteral("!") : QString());

        if (m_told.contains(once))
        {
            continue;
        }

        m_told.insert(once);
        emit notificationRaised(
        {
            FleetEvents::kCertificates,
            QStringLiteral("cert:") + once,
            d.text(now),
            {},
            urgent ? notify::Severity::Critical : notify::Severity::Warning,
            d.kind == Due::Kind::Policy || d.kind == Due::Kind::Expiry
                ? QStringLiteral("page:rollouts")
                : QStringLiteral("page:accounts")
        });
    }
}

// The new key is made and kept here; only the request leaves. The key before goes on approving until the trust file
// lists the new one, which is when FleetTrust switches over.
void CertificateKeeper::askForMine(TimePoint now)
{
    KeyRing& ring = KeyRing::shared();
    const auto active = ring.approver();
    const auto me = active ? KnownFleet::shared().holder(active->publicKey) : std::nullopt;

    if (!me || !m_client->connected() || !ring.lasting())
    {
        return;
    }

    const std::string fingerprint = KeyFingerprint::of(active->publicKey);

    const auto hasFingerprint = [&](const AccountCertificate& c)
    {
        return c.fingerprint() == fingerprint;
    };

    const auto mine = std::ranges::find_if(me->certificates, hasFingerprint);
    if (mine == me->certificates.end() || now < mine->until - me->renewBefore())
    {
        return;
    }

    auto next = ring.next();

    std::string why;
    if (!next && !ring.addNext(base::Crypto::generateKeyPair().secretKey, &why))
    {
        return emit problem(q(why));
    }

    next = ring.next();

    const std::string wanted = next ? KeyFingerprint::of(next->publicKey) : std::string();

    if (!next || m_left == wanted || KnownFleet::shared().holder(next->publicKey))
    {
        return;
    }

    const auto secret = ring.secretOf(next->publicKey);
    const auto present = ring.secretOf(active->publicKey);

    if (!secret.ok() || !present.ok())
    {
        return emit problem(q(secret.ok() ? present.error : secret.error));
    }

    leave(wanted, Renewal::make(me->id, secret.key, present.key));
}

void CertificateKeeper::leave(const std::string& fingerprint, const std::string& request)
{
    auto done = [this, self = QPointer(this), fingerprint](int status, const QJsonObject&)
    {
        if (!self || status != 200)
        {
            return; // again in an hour
        }

        m_left = fingerprint;
        emit asked();
    };

    m_client->request("POST", QStringLiteral("/admin/requests"),
                      QByteArray::fromStdString(Json().set("request", request).dump()), std::move(done));
}

void CertificateKeeper::renewWithSavedRoot()
{
    const auto root = KnownFleet::shared().root();

    if (m_renewing || !root || !KeyRing::shared().hasRootKey(root->key()) || !m_client->connected() || !m_admin ||
        !m_admin())
    {
        return;
    }

    m_renewing = true;

    auto err = [this, self = QPointer(this), id = root->key()](bool ok)
    {
        if (!self)
        {
            return;
        }

        m_renewing = false;

        if (!ok || m_desk->ready() == 0)
        {
            return;
        }

        const auto key = KeyRing::shared().rootKey(id);

        if (!key.ok())
        {
            return emit problem(q(key.error));
        }

        m_renewing = true;

        auto then = [this, self](bool)
        {
            if (self)
            {
                m_renewing = false;
            }
        };

        m_desk->renewAll(key.key, std::move(then));
    };

    m_desk->load(std::move(err));
}

} // namespace updraft::fleet_ui
