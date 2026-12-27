#include "updraft/fleet_ui/FleetDesk.h"

#include "updraft/base/Fs.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet_ui/ApproverChange.h"
#include "updraft/qt_convert/QtTime.h"

#include <QFileDialog>
#include <QLocale>

#include <algorithm>

namespace updraft::fleet_ui
{

using certs::Certificate;
using keys::KnownFleet;
using ui_style::Tone;

namespace
{

QString day(base::TimePoint t)
{
    return QLocale().toString(QtTime::fromStd(t).toLocalTime().date(), QLocale::ShortFormat);
}

}

QString FleetDesk::q(const std::string& s)
{
    return QString::fromStdString(s);
}

FleetDesk::FleetDesk(FleetTrust* trust, QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_trust(trust),
      m_client(client),
      m_pick(
          []
          {
              return QFileDialog::getOpenFileName(nullptr, tr("Root certificate"), {},
                                                  tr("Certificates (*.pem *.crt *.cer)"));
          }),
      m_accounts({ "name", "about", "may", "tone" })
{
    connect(trust, &FleetTrust::changed, this, &FleetDesk::look);
    connect(trust, &FleetTrust::problemChanged, this, &FleetDesk::changed);
    connect(client, &QtFleetClient::connectionChanged, this, &FleetDesk::changed);
    look();
}

QString FleetDesk::printed(std::string_view publicKey)
{
    constexpr qsizetype kGroup = 8;
    constexpr qsizetype kLine = 32;
    const QString whole = q(fleet::KeyFingerprint::of(publicKey));
    QString out;

    for (qsizetype at = 0; at < whole.size(); at += kGroup)
    {
        if (at > 0)
        {
            out += at % kLine == 0 ? u'\n' : u' ';
        }

        out += whole.mid(at, kGroup);
    }

    return out;
}

void FleetDesk::look()
{
    m_root = KnownFleet::shared().root();
    QList<QVariantMap> rows;

    const auto now = base::Time::now();
    if (const auto& file = m_trust->trust().file())
    {
        for (const Account& a : file->accounts)
        {
            base::TimePoint until{};

            for (const AccountCertificate& c : a.certificates)
            {
                until = std::max(until, c.until);
            }

            const bool ended = until <= now;
            const QString kind = ApproverChange::kindName(a.kind);
            rows << QVariantMap
            {
                {
                    "key",
                    q(a.id)
                },
                {
                    "name",
                    q(a.name())
                },
                {
                    "may",
                    a.may.empty() ? tr("Nothing") : FleetTrust::mayText(a)
                },
                {
                    "about",
                    (ended ? tr("%1, ended %2") : tr("%1, until %2")).arg(kind, day(until))
                },
                {
                    "tone",
                    int(ended ? Tone::Danger : Tone::Neutral)
                }
            };
        }
    }

    m_accounts.put(rows);
    emit changed();
}

QString FleetDesk::until() const
{
    return m_root ? day(m_root->until()) : QString();
}

QString FleetDesk::file() const
{
    const auto& file = m_trust->trust().file();
    return file ? tr("Number %1, made %2").arg(file->serial).arg(day(file->issued)) : QString();
}

QString FleetDesk::words() const
{
    if (!known())
    {
        return tr("No root certificate yet, so nothing can be approved.");
    }

    if (m_trust->trust().file() || !trouble().isEmpty())
    {
        return {}; // the server has one, and trouble() says what is wrong with it
    }

    return m_client->connected() ? tr("The server has no trust file yet.")
                                 : tr("No trust file yet. It comes from the server once you are connected.");
}

QString FleetDesk::commands()
{
    QStringList all;

    for (const fleet::Rights::Entry& e : fleet::Rights::table())
    {
        if (e.person)
        {
            all << q(fleet::Rights::of(e.action)).section(u':', 1);
        }
    }

    return all.join(QStringLiteral(", "));
}

void FleetDesk::say(const QString& problem, const QString& said)
{
    m_problem = problem;
    m_said = said;
    emit changed();
}

void FleetDesk::choose()
{
    const QString file = m_pick();

    if (file.isEmpty())
    {
        return;
    }

    std::string why;
    const auto pem = base::Fs::readFile(file.toStdString(), Certificate::kMaxPem, &why);
    const auto root = pem ? Certificate::parseRoot(*pem, &why) : std::nullopt;

    if (!root)
    {
        return say(q(why));
    }

    say({});
    take(*root, {});
}

// Asks before the accounts of another fleet stop counting. The root may have changed while the question was open: then
// it is another question.
void FleetDesk::take(const Certificate& root, const std::string& before)
{
    const auto now = KnownFleet::shared().root();

    if (!now || now->der() == root.der() || now->der() == before)
    {
        return use(root);
    }

    if (!m_ask)
    {
        return;
    }

    m_ask(
    {
        tr("Change the fleet?"),
        tr("This computer stops trusting accounts of the fleet “%1”.").arg(q(now->name())) +
            QStringLiteral("\n\n") + tr("Root certificate now: %1\n%2").arg(q(now->name()), printed(now->key())) +
            QStringLiteral("\n\n") + tr("The one you chose: %1\n%2").arg(q(root.name()), printed(root.key())),
        tr("Change")
    },
          [this, root, asked = now->der()]
          {
              take(root, asked);
          });
}

void FleetDesk::use(const Certificate& root)
{
    if (!m_trust->setRoot(root))
    {
        return emit changed(); // trouble() says why
    }

    look();
    const bool there = m_root && m_root->der() == root.der();
    say(there ? QString() : tr("This fleet has a newer root certificate, which is kept."),
        there ? tr("Compare the fingerprint with whoever set the fleet up.") : QString());
}

} // namespace updraft::fleet_ui
