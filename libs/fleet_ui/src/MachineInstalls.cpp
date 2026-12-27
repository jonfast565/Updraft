#include "updraft/fleet_ui/MachineInstalls.h"
#include "updraft/fleet_ui/RemovedText.h"
#include "updraft/fleet_ui/ResultText.h"
#include "updraft/ui_style/Theme.h"

#include <QLocale>

namespace updraft::fleet_ui
{

using ui_style::Tone;

MachineInstalls::MachineInstalls(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_timer(client),
      m_rows({ "title", "line", "tone", "time" })
{
    m_timer.setInterval(kPollMs);
    connect(&m_timer, &LiveTimer::timeout, this, &MachineInstalls::poll);
}

void MachineInstalls::forgetLog()
{
    ++m_generation;
    m_after = 0;
    m_final = m_inFlight = false;
    m_note.clear();
    m_chunks = {};
    emit logChanged();
}

void MachineInstalls::watch(const QString& machine)
{
    if (machine == m_machine)
    {
        return;
    }

    m_machine = machine;
    m_log.clear();
    m_kept.clear();
    m_known = false;
    forgetLog();
    m_rows.put({});
    emit changed();
    m_timer.setTopics(machine.isEmpty() ? QStringList() : QStringList{ QStringLiteral("installs:") + machine });

    if (machine.isEmpty())
    {
        return m_timer.stop();
    }

    m_timer.start();
    poll();
}

void MachineInstalls::choose(const QString& log)
{
    if (log == m_log)
    {
        return;
    }

    m_log = log;
    forgetLog();
    emit changed();

    if (!log.isEmpty())
    {
        fetchLog();
    }
}

void MachineInstalls::poll()
{
    fetchInstalls();

    if (!m_log.isEmpty() && !m_final && !m_inFlight)
    {
        fetchLog();
    }
}

QVariantMap MachineInstalls::row(const QJsonObject& o)
{
    const QString state = o.value(u"state").toString();
    const bool going = state == u"running" || state == u"paused" || state == u"held" || state == u"handed-off";
    const Tone tone = going ? Tone::Accent : state == u"succeeded" ? Tone::Success : Tone::Danger;
    QString line = ResultText::install(state);

    if (o.value(u"command").toBool())
    {
        line += tr(", sent from here");
    }

    if (o.contains(u"output_removed"))
    {
        line += tr(", log removed");
    }

    return
    {
        { "key", o.value(u"log").toString() },
        { "title", QStringLiteral("%1 %2").arg(o.value(u"product").toString(), o.value(u"version").toString()) },
        { "line", line },
        { "tone", int(tone) },
        {
            "time",
            QLocale().toString(QDateTime::fromString(o.value(u"started").toString(), Qt::ISODate).toLocalTime(),
                               QLocale::ShortFormat)
        }
    };
}

void MachineInstalls::fetchInstalls()
{
    m_client->poll(QStringLiteral("/admin/machines/%1/installs").arg(m_machine),
                   [this, self = QPointer(this), machine = m_machine](int status, const QJsonObject& body)
                   {
                       if (!self || machine != m_machine || status != 200)
                       {
                           return;
                       }

                       QList<QVariantMap> rows;

                       for (const QJsonValue& v : body.value(u"installs").toArray())
                       {
                           rows << row(v.toObject());
                       }

                       m_rows.put(rows);
                       m_kept = RemovedText::kept(body, tr("Entries"));
                       m_known = true;
                       emit changed();

                       if (m_rows.rowOf(m_log) < 0)
                       {
                           choose(rows.isEmpty()
                                      ? QString()
                                      : rows.first().value("key").toString()); // the newest, so its log shows at once
                       }
                   });
}

void MachineInstalls::fetchLog()
{
    m_inFlight = true;
    const QString path =
        QStringLiteral("/admin/machines/%1/installs/%2/output?after=%3").arg(m_machine, m_log).arg(m_after);
    m_client->poll(path,
                   [this, self = QPointer(this), gen = m_generation](int status, const QJsonObject& body)
                   {
                       if (!self || gen != m_generation)
                       {
                           return;
                       }

                       m_inFlight = false;

                       if (status == 200)
                       {
                           return took(body);
                       }

                       if (status != 403)
                       {
                           return;
                       }

                       m_final = true; // the role may not read this
                       m_note = body.value(u"message").toString();
                       emit changed();
                   });
}

void MachineInstalls::took(const QJsonObject& page)
{
    for (const QJsonValue& c : page.value(u"chunks").toArray())
    {
        m_chunks.append(c);
    }

    m_after = page.value(u"next").toInteger(m_after);
    emit logChanged();

    if (page.value(u"more").toBool())
    {
        return fetchLog();
    }

    m_final = page.value(u"final").toBool();
    QStringList note;

    if (const QString removed = RemovedText::note(page, tr("The log")); !removed.isEmpty())
    {
        note << removed;
    }

    if (page.value(u"truncated").toBool())
    {
        note << tr("Cut short at the agent's limit.");
    }

    m_note = note.join(u' ');
    emit changed();
}

} // namespace updraft::fleet_ui
