#include "updraft/fleet_ui/MachineHistory.h"
#include "updraft/fleet/ChangeWords.h"

#include <QDateTime>
#include <QJsonArray>
#include <QLocale>
#include <QPointer>

namespace updraft::fleet_ui
{

MachineHistory::MachineHistory(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_timer(client),
      m_rows({ "name", "text", "time" })
{
    m_timer.setInterval(kPollMs);
    connect(&m_timer, &LiveTimer::timeout, this,
            [this]
            {
                ask(0);
            });
}

void MachineHistory::watch(const QString& machine)
{
    if (machine == m_machine)
    {
        return;
    }

    m_machine = machine;
    m_known = m_failed = m_more = false;
    m_rows.put({});
    emit changed();
    m_timer.setTopics(machine.isEmpty() ? QStringList() : QStringList{ QStringLiteral("machine:") + machine });

    if (machine.isEmpty())
    {
        return m_timer.stop();
    }

    m_timer.start();
    ask(0);
}

void MachineHistory::older()
{
    if (m_more && m_rows.count() > 0)
    {
        ask(m_rows.rows().last().value("key").toLongLong());
    }
}

void MachineHistory::ask(qint64 before)
{
    const QString path = QStringLiteral("/admin/changes?machine=%1").arg(m_machine) +
                         (before > 0 ? QStringLiteral("&before=%1").arg(before) : QString());
    m_client->poll(path,
                   [this, self = QPointer(this), machine = m_machine, before](int status, const QJsonObject& body)
                   {
                       if (!self || machine != m_machine)
                       {
                           return;
                       }

                       m_failed = status != 200;

                       if (!m_failed)
                       {
                           took(body, before);
                       }

                       emit changed();
                   });
}

// The first page again keeps what was loaded below it; only when it no longer meets that does the list start over.
void MachineHistory::took(const QJsonObject& page, qint64 before)
{
    QList<QVariantMap> rows;

    for (const QJsonValue& c : page.value(u"changes").toArray())
    {
        const std::string item = c[u"item"].toString().toStdString();
        const QDateTime at = QDateTime::fromString(c[u"at"].toString(), Qt::ISODate).toLocalTime();
        rows << QVariantMap
        {
            {
                "key",
                QString::number(c[u"id"].toInteger())
            },
            {
                "name",
                QString::fromStdString(fleet::ChangeWords::name(item))
            },
            {
                "text",
                QString::fromStdString(
                    fleet::ChangeWords::text(item, c[u"before"].toString().toStdString(),
                                             c[u"after"].toString().toStdString()))
            },
            {
                "time",
                QLocale().toString(at, QLocale::ShortFormat)
            }
        };
    }

    const auto id = [](const QVariantMap& row)
    {
        return row.value("key").toLongLong();
    };

    const QList<QVariantMap> had = m_rows.rows();
    const bool meets = !rows.isEmpty() && !had.isEmpty() && id(had.first()) >= id(rows.last());
    bool more = page.value(u"more").toBool();

    if (before > 0)
    {
        rows = had + rows;
    }
    else if (meets && id(had.last()) < id(rows.last()))
    {
        for (const QVariantMap& row : had)
        {
            if (id(row) < id(rows.last()))
            {
                rows << row;
            }
        }

        more = m_more;
    }

    m_rows.put(rows);
    m_more = more;
    m_kept = page.value(u"kept_days").toInt();
    m_known = true;
}

QString MachineHistory::note() const
{
    if (m_failed)
    {
        return m_known ? tr("The newest changes can't be loaded.") : tr("The history can't be loaded.");
    }

    if (!m_known)
    {
        return tr("Loading");
    }

    if (m_rows.count() == 0)
    {
        return tr("No change yet.");
    }

    return m_more || m_kept <= 0 ? QString()
           : m_kept == 1         ? tr("Kept for a day.")
                                 : tr("Kept for %1 days.").arg(m_kept);
}

} // namespace updraft::fleet_ui
