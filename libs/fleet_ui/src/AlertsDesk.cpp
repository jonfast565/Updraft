#include "updraft/fleet_ui/AlertsDesk.h"

#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/ServerReason.h"

#include <QJsonDocument>
#include <QLocale>

namespace updraft::fleet_ui
{

using ui_style::Tone;

namespace
{

QDateTime timeOf(const QJsonValue& v)
{
    return QDateTime::fromString(v.toString(), Qt::ISODate);
}

}

AlertsDesk::AlertsDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_rows({ "text", "line", "tone", "machine", "fresh" }),
      m_silences({ "text", "line" }),
      m_timer(core->client())
{
    m_timer.setInterval(15000);
    m_timer.setTopics({ QStringLiteral("alerts") });
    connect(&m_timer, &LiveTimer::timeout, this, &AlertsDesk::fetch);
    connect(core->client(), &QtFleetClient::connectionChanged, this,
            [this](bool on)
            {
                if (on)
                {
                    fetch();
                }
            });
    connect(core->session(), &SessionController::changed, this, &AlertsDesk::changed);
    m_timer.start();
}

void AlertsDesk::empty()
{
    m_problem.clear();
    put({});
}

void AlertsDesk::fetch()
{
    if (!m_core->client()->configured() || !m_core->client()->connected())
    {
        return;
    }

    m_core->client()->poll(
        QStringLiteral("/admin/alerts"),
        [this, self = QPointer(this)](int status, const QJsonObject& answer)
        {
            if (!self || !m_core->client()->configured())
            {
                return;
            }

            m_problem =
                status == 200
                    ? QString()
                    : tr("Alerts can't be read: %1").arg(ServerReason::text(status, answer[u"message"].toString()));

            if (status == 200)
            {
                put(answer);
            }
            else
            {
                emit changed();
            }
        });
}

QString AlertsDesk::nameOf(const QString& machine) const
{
    const QJsonObject m = m_core->machineById(machine);
    const QString label = m[u"label"].toString(), host = m[u"hostname"].toString();
    return !label.isEmpty() ? label : !host.isEmpty() ? host : machine.left(12);
}

void AlertsDesk::put(const QJsonObject& answer)
{
    QList<QVariantMap> rows, silences;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    m_fresh = 0;

    for (const QJsonValue& a : answer[u"alerts"].toArray())
    {
        const QString seen = a[u"acknowledged_by"].toString();
        const bool fresh = a[u"acknowledged"].toString().isEmpty();

        QStringList line
        {
            tr("Since %1").arg(QLocale().toString(timeOf(a[u"since"]).toLocalTime(), QLocale::ShortFormat)),
            a[u"evidence"].toString()
        };

        if (!fresh)
        {
            line << tr("Seen by %1").arg(seen);
        }

        if (a[u"silenced"].toBool())
        {
            line << tr("Silenced");
        }

        line.removeAll(QString());
        m_fresh += fresh;

        rows << QVariantMap
        {
            {
                "key",
                QString::number(a[u"id"].toInteger())
            },
            {
                "text",
                tr("%1: %2").arg(a[u"name"].toString(), a[u"title"].toString())
            },
            {
                "line",
                line.join(QStringLiteral(" · "))
            },
            {
                "tone",
                int(fresh ? Tone::Danger : Tone::Neutral)
            },
            {
                "machine",
                a[u"machine"].toString()
            },
            {
                "fresh",
                fresh
            }
        };
    }

    for (const QJsonValue& s : answer[u"silences"].toArray())
    {
        const QString tag = s[u"tag"].toString(), machine = s[u"machine"].toString();
        silences << QVariantMap
        {
            {
                "key",
                tag.isEmpty() ? "machine:" + machine : "tag:" + tag
            },
            {
                "text",
                tag.isEmpty() ? tr("Silenced: %1").arg(nameOf(machine))
                              : tr("Silenced: machines tagged “%1”").arg(tag)
            },
            {
                "line",
                tr("Until %1, by %2")
                    .arg(QLocale().toString(timeOf(s[u"until"]).toLocalTime(), QLocale::ShortFormat),
                         s[u"by"].toString())
            }
        };
    }

    m_total = answer[u"total"].toInt();
    m_stuck = answer[u"stuck"].toBool();
    m_rows.put(rows);
    m_silences.put(silences);
    emit changed();
}

QString AlertsDesk::title() const
{
    if (m_total > m_rows.count())
    {
        return tr("Alerts: the newest %1 of %2").arg(m_rows.count()).arg(m_total);
    }

    return m_rows.count() > 0 ? tr("Alerts: %1").arg(m_rows.count()) : tr("Alerts");
}

QString AlertsDesk::note() const
{
    if (!m_problem.isEmpty())
    {
        return m_problem;
    }

    return m_stuck ? tr("The server can't send its alerts. An admin sees why in Settings, Alerts.") : QString();
}

QString AlertsDesk::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

void AlertsDesk::send(const QString& path, const QJsonObject& body)
{
    m_core->client()->request("POST", path, QJsonDocument(body).toJson(QJsonDocument::Compact),
                              [this, self = QPointer(this)](int status, const QJsonObject& answer)
                              {
                                  if (!self)
                                  {
                                      return;
                                  }

                                  if (status != 200)
                                  {
                                      m_core->showNotice(ServerReason::text(status, answer[u"message"].toString()),
                                                         Tone::Danger);
                                  }

                                  fetch();
                              });
}

void AlertsDesk::acknowledge(const QJsonArray& ids)
{
    if (!ids.isEmpty() && m_core->operatorOrSay())
    {
        send(QStringLiteral("/admin/alerts/acknowledge"), { { "alerts", ids } });
    }
}

void AlertsDesk::acknowledge(const QString& key)
{
    acknowledge(QJsonArray{ key.toLongLong() });
}

void AlertsDesk::acknowledgeAll()
{
    QJsonArray ids;

    for (const QVariantMap& r : m_rows.rows())
    {
        if (r.value(QStringLiteral("fresh")).toBool())
        {
            ids << r.value(QStringLiteral("key")).toLongLong();
        }
    }

    acknowledge(ids);
}

void AlertsDesk::askToSilence(const QString& key)
{
    const int row = m_rows.rowOf(key);

    if (row < 0 || !m_core->operatorOrSay())
    {
        return;
    }

    m_machine = m_rows.rows()[row].value(QStringLiteral("machine")).toString();
    m_name = nameOf(m_machine);
    m_tags.clear();

    for (const QJsonValue& t : m_core->machineById(m_machine)[u"tags"].toArray())
    {
        m_tags << t.toString();
    }

    emit silencingChanged();
    emit silenceAsked();
}

QStringList AlertsDesk::whom() const
{
    QStringList out{ tr("Only %1").arg(m_name) };

    for (const QString& t : m_tags)
    {
        out << tr("All machines tagged “%1”").arg(t);
    }

    return out;
}

void AlertsDesk::silence(int whom, int span)
{
    static constexpr int kHours[] = { 1, 4, 24, 7 * 24, 30 * 24 };

    if (m_machine.isEmpty() || whom < 0 || whom > m_tags.size() || span < 0 || span >= int(std::size(kHours)))
    {
        return;
    }

    QJsonObject body
    {
        {
            "until",
            QDateTime::currentDateTimeUtc().addSecs(kHours[span] * 3600LL).toString(Qt::ISODate)
        }
    };

    body.insert(whom == 0 ? QStringLiteral("machine") : QStringLiteral("tag"),
                whom == 0 ? m_machine : m_tags[whom - 1]);
    send(QStringLiteral("/admin/alerts/silence"), body);
}

void AlertsDesk::tellAgain(const QString& silence)
{
    const qsizetype colon = silence.indexOf(u':');
    if (colon > 0 && m_core->operatorOrSay())
    {
        send(QStringLiteral("/admin/alerts/silence"),
             { { silence.left(colon), silence.mid(colon + 1) }, { "until", "" } });
    }
}

} // namespace updraft::fleet_ui
