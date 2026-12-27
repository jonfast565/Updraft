#include "updraft/ui/HealthDesk.h"

#include "updraft/model/DiskReport.h"
#include "updraft/ui/Moments.h"
#include "updraft/ui_style/Theme.h"

#include <QLocale>

namespace updraft::ui
{

using base::Json;
using ui_style::Tone;

namespace
{

QString q(const Json& j)
{
    return QString::fromStdString(j.asString());
}

QString number(double v)
{
    return QLocale().toString(v, 'f', v < 10 && v != int(v) ? 1 : 0);
}

QVariantMap need(const QString& title, const QString& text, Tone tone)
{
    return
    {
        { QStringLiteral("title"), title },
        { QStringLiteral("text"), text },
        { QStringLiteral("tone"), int(tone) }
    };
}

}

HealthDesk::HealthDesk(PortalLink* link, QObject* parent)
    : QObject(parent),
      m_link(link)
{
    m_again.setInterval(30000);
    connect(&m_again, &QTimer::timeout, this, &HealthDesk::ask);
    connect(link, &PortalLink::changed, this, &HealthDesk::connected);
    connect(link, &PortalLink::happened, this,
            [this](const QString& event)
            {
                if (event == u"healthChanged" && m_shown)
                {
                    ask();
                }
            });
}

void HealthDesk::connected()
{
    const bool online = m_link->client().connected();
    if (std::exchange(m_online, online) == online)
    {
        return;
    }

    m_health = {};
    m_asking = m_offered = false;
    emit changed();

    if (!m_online)
    {
        return;
    }

    m_link->client().call("selfService", {},
                          [this](const ipc::Reply& r)
                          {
                              m_offered = r.error.empty() && r.result["health"].asBool();
                              emit changed();

                              if (m_shown)
                              {
                                  ask();
                              }
                          });
}

void HealthDesk::setShown(bool on)
{
    if (std::exchange(m_shown, on) == on)
    {
        return;
    }

    if (on)
    {
        m_again.start();
        ask();
    }
    else
    {
        m_again.stop();
    }

    emit changed();
}

void HealthDesk::ask()
{
    if (!m_offered || std::exchange(m_asking, true))
    {
        return;
    }

    m_link->client().call("health", {},
                          [this](const ipc::Reply& r)
                          {
                              m_asking = false;

                              if (r.error.empty())
                              {
                                  m_health = r.result;
                              }

                              emit changed();
                          });
}

QVariantList HealthDesk::needs() const
{
    QVariantList all;

    if (known())
    {
        for (const Json& d : m_health["disks"]["disks"].array())
        {
            if (d["health"].asString() == "failing")
            {
                all << need(tr("The disk %1 is failing").arg(q(d["model"]).isEmpty() ? q(d["name"]) : q(d["model"])),
                            tr("Save your files elsewhere now, and tell whoever looks after this computer."),
                            Tone::Danger);
            }
        }

        for (const QVariant& v : volumes())
        {
            if (const QVariantMap m = v.toMap(); m[QStringLiteral("full")].toBool())
            {
                all << need(tr("%1 is almost full").arg(m[QStringLiteral("name")].toString()),
                            tr("Delete what you no longer need, or move it elsewhere."), Tone::Warning);
            }
        }

        if (m_health["restart"].asBool())
        {
            all << need(tr("A restart is waiting"), tr("Updates finish with it."), Tone::Accent);
        }
    }

    return all;
}

QVariantList HealthDesk::advice() const
{
    QVariantList all;

    for (const Json& a : m_health["advice"]["items"].array())
    {
        all << need(q(a["title"]), q(a["text"]), Tone::Warning);
    }

    return all;
}

// As people know it, not where it is mounted.
QString HealthDesk::called(const Json& volume)
{
    if (volume["name"].asString() == DiskReport::kSystem)
    {
        return tr("System disk");
    }

    const QString shown = q(volume["shown"]);
    return shown.startsWith(u"/Volumes/") ? shown.mid(9) : shown;
}

QString HealthDesk::verdict() const
{
    return known() && needs().isEmpty() && advice().isEmpty() ? tr("Nothing needs attention") : QString();
}

QString HealthDesk::fleetNote() const
{
    const QDateTime at = Moments::parse(q(m_health["advice"]["at"]));

    if (m_health["advice"]["items"].size() == 0 || !at.isValid())
    {
        return {};
    }

    return tr("From your fleet, as of %1").arg(QLocale().toString(at.toLocalTime(), QLocale::ShortFormat));
}

QVariantList HealthDesk::volumes() const
{
    QVariantList all;

    for (const Json& v : m_health["disks"]["volumes"].array())
    {
        const double total = v["total_gb"].asNumber(), used = v["used_gb"].asNumber();

        if (total <= 0)
        {
            continue;
        }

        all << QVariantMap
        {
            {
                QStringLiteral("name"),
                called(v)
            },
            {
                QStringLiteral("share"),
                used / total
            },
            {
                QStringLiteral("full"),
                used * 100 >= total * kFullPercent
            },
            {
                QStringLiteral("text"),
                tr("%1 of %2 GB free").arg(number(std::max(0.0, total - used)), number(total))
            }
        };
    }

    return all;
}

QString HealthDesk::healthText(const Json& disk)
{
    const std::string& h = disk["health"].asString();
    return h == "good" ? tr("Good") : h == "failing" ? tr("Failing") : tr("Not known");
}

QVariantList HealthDesk::facts() const
{
    if (!known())
    {
        return {};
    }

    QVariantList all;
    const auto fact = [&all](const QString& label, const QString& value, Tone tone = Tone::Neutral)
    {
        all << QVariantMap
        {
            {
                QStringLiteral("label"),
                label
            },
            {
                QStringLiteral("value"),
                value
            },
            {
                QStringLiteral("tone"),
                int(tone)
            }
        };
    };

    for (const Json& d : m_health["disks"]["disks"].array())
    {
        fact(tr("Disk %1").arg(q(d["model"]).isEmpty() ? q(d["name"]) : q(d["model"])), healthText(d),
             d["health"].asString() == "failing" ? Tone::Danger : Tone::Neutral);
    }

    if (const Json& m = m_health["memory"]; m.isObject())
    {
        fact(tr("Memory"),
             tr("%1 of %2 GB in use").arg(number(m["used_gb"].asNumber()), number(m["total_gb"].asNumber())));
    }

    if (m_health["cpu_percent"].isNumber())
    {
        fact(tr("Processor"), tr("%1% busy").arg(qRound(m_health["cpu_percent"].asNumber())));
    }

    if (const qint64 s = m_health["uptime_s"].asInt(); s > 0)
    {
        fact(tr("Running since"), QLocale().toString(QDateTime::currentDateTime().addSecs(-s), QLocale::ShortFormat));
    }

    return all;
}

} // namespace updraft::ui
