#include "updraft/people_ui/SavedKeysDesk.h"

#include "updraft/base/Time.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/Rights.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/people_ui/FleetDesk.h"

#include <QFileDialog>

namespace updraft::fleet_ui
{

using fleet::KeyFingerprint;
using keys::KeyRing;
using keys::SavedKey;
using keys::ApprovalKey;
using keys::State;
using ui_style::Tone;

QString SavedKeysDesk::q(const std::string& s)
{
    return QString::fromStdString(s);
}

QString SavedKeysDesk::age(const std::string& added)
{
    const auto then = base::Time::parseIso(added);

    if (!then)
    {
        return SavedKeysDesk::tr("Age not known");
    }

    const auto days = std::chrono::duration_cast<std::chrono::days>(base::Time::now() - *then).count();

    return days < 1    ? SavedKeysDesk::tr("Saved today")
           : days == 1 ? SavedKeysDesk::tr("Saved yesterday")
                       : SavedKeysDesk::tr("Saved %1 days ago").arg(days);
}

QString SavedKeysDesk::holderOf(const std::string& publicKey)
{
    const auto who = keys::KnownFleet::shared().holder(publicKey);

    return who ? q(who->name()) : QString();
}

SavedKeysDesk::SavedKeysDesk(QObject* parent)
    : QObject(parent),
      m_pick(
          []
          {
              return QFileDialog::getOpenFileName(nullptr, tr("Approval key file"));
          }),
      m_rows({ "name", "how", "tone", "age", "whole", "brief" })
{
    refresh();
}

QString SavedKeysDesk::words() const
{
    return tr("Kept in %1. Anything running in your account can approve with them while you are logged in. The file you choose is not changed. A retired key approves nothing, but still opens what was encrypted for it.")
        .arg(q(KeyRing::shared().where()));
}

void SavedKeysDesk::refresh()
{
    std::string problem;
    KeyRing& ring = KeyRing::shared();
    QList<QVariantMap> rows;

    for (const SavedKey& k : ring.all(&problem))
    {
        const std::string whole = KeyFingerprint::of(k.publicKey);
        const QString who = holderOf(k.publicKey);
        const QString how = k.state == State::Active ? tr("In use")
                            : k.state == State::Next ? tr("Next")
                                                     : tr("Retired");
        rows << QVariantMap
        {
            {
                "key",
                q(whole)
            },
            {
                "name",
                who.isEmpty() ? tr("No account yet") : who
            },
            {
                "how",
                how
            },
            {
                "tone",
                int(k.state == State::Active ? Tone::Success : Tone::Neutral)
            },
            {
                "age",
                age(k.added)
            },
            {
                "whole",
                FleetDesk::printed(k.publicKey)
            },
            {
                "brief",
                q(KeyFingerprint::shortForm(whole))
            }
        };
    }

    m_rows.put(rows);
    m_trouble = q(problem);
    m_whyNotAdd = !problem.empty()  ? tr("The saved keys can't be read.")
                  : !ring.lasting() ? tr("This computer has no secret store, so no key can be saved.")
                  : ring.next()     ? tr("Your next key still waits for its certificate.")
                                    : QString(); // not in the middle of a change of keys
    emit changed();
}

QString SavedKeysDesk::inUse() const
{
    if (!m_trouble.isEmpty())
    {
        return tr("Can't be read");
    }

    const auto approver = KeyRing::shared().approver();

    if (!approver)
    {
        return m_rows.count() > 0 ? tr("None in use") : tr("None saved");
    }

    const QString who = holderOf(approver->publicKey);

    return who.isEmpty() ? tr("No certificate yet") : who;
}

void SavedKeysDesk::say(const QString& text, Tone tone)
{
    m_said = text;
    m_tone = tone;
    emit changed();
}

// Without a certificate for it nothing that a new key approves counts, so taking another by mistake would stop every
// command.
void SavedKeysDesk::add()
{
    if (!m_whyNotAdd.isEmpty())
    {
        return;
    }

    const QString file = m_pick();

    if (file.isEmpty())
    {
        return;
    }

    const auto key = ApprovalKey::load(keys::KeyRef::file(file.toStdString()));

    if (!key.ok())
    {
        return say(q(key.error));
    }

    say({});

    const std::string pub = ApprovalKey::publicKeyOf(key.key);
    const auto now = KeyRing::shared().approver();

    if (!now || now->publicKey == pub)
    {
        return save(file, pub);
    }

    if (!m_ask)
    {
        return;
    }

    auto saveKey = [this, file, pub]
    {
        save(file, pub);
    };

    m_ask(
    {
        tr("Replace the key?"),
        tr("Machines refuse what the new key approves until it has a certificate.") + QStringLiteral("\n\n") +
            tr("In use now:\n%1").arg(FleetDesk::printed(now->publicKey)) + QStringLiteral("\n\n") +
            tr("The new one:\n%1").arg(FleetDesk::printed(pub)),
        tr("Replace")
    },
          std::move(saveKey));
}

void SavedKeysDesk::save(const QString& file, const std::string& publicKey)
{
    const auto key = ApprovalKey::load(keys::KeyRef::file(file.toStdString()));

    if (!key.ok())
    {
        return say(q(key.error));
    }

    if (ApprovalKey::publicKeyOf(key.key) != publicKey)
    {
        return say(tr("The file has another key in it now. Nothing was saved."));
    }

    std::string why;
    if (!KeyRing::shared().add(key.key, &why))
    {
        return say(q(why));
    }

    refresh();

    const QString brief = q(KeyFingerprint::shortForm(KeyFingerprint::of(publicKey)));
    const bool counts = !holderOf(publicKey).isEmpty();

    say(counts ? tr("Saved. %1 approves from now on.").arg(brief)
               : tr("Saved. Machines refuse what %1 approves until it has a certificate.").arg(brief),
        counts ? Tone::Success : Tone::Warning);
    emit saved();
}

std::string SavedKeysDesk::publicKeyOf(const QString& row)
{
    for (const SavedKey& k : KeyRing::shared().all())
    {
        if (q(KeyFingerprint::of(k.publicKey)) == row)
        {
            return k.publicKey;
        }
    }

    return {};
}

void SavedKeysDesk::remove(const QString& key)
{
    const std::string pub = publicKeyOf(key);

    if (pub.empty())
    {
        return refresh(); // another program was faster
    }

    if (!m_ask)
    {
        return;
    }

    say({});

    const QString who = holderOf(pub);

    auto dropKey = [this, pub]
    {
        drop(pub);
    };

    m_ask(
    {
        tr("Remove the key?"),
        tr("This can't be undone. Without another copy, nobody can open what was encrypted for this key.") +
            QStringLiteral("\n\n") + (who.isEmpty() ? tr("No account yet") : who) + u'\n' + FleetDesk::printed(pub),
        tr("Remove")
    },
          std::move(dropKey));
}

void SavedKeysDesk::drop(const std::string& publicKey)
{
    std::string why;
    if (!KeyRing::shared().remove(publicKey, &why))
    {
        return say(q(why));
    }

    refresh();
    say(tr("Removed %1.").arg(q(KeyFingerprint::shortForm(KeyFingerprint::of(publicKey)))), Tone::Neutral);
    emit saved();
}

} // namespace updraft::fleet_ui
