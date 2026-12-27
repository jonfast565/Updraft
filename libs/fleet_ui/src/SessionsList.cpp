#include "updraft/fleet_ui/SessionsList.h"

#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/ServerReason.h"

#include <QPointer>

namespace updraft::fleet_ui
{

SessionsList::SessionsList(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_rows({ "text", "line", "whyNot" })
{}

void SessionsList::setPath(const QString& path)
{
    if (path == m_path)
    {
        return;
    }

    m_path = path;
    ++m_turn;
    m_waiting.clear();
    m_state = Loading;
    m_problem.clear();
    m_rows.put({});
    emit changed();
}

void SessionsList::load(Then then)
{
    if (m_path.isEmpty())
    {
        return;
    }

    if (then)
    {
        m_waiting << std::move(then);
    }

    m_client->request("GET", m_path, {},
                      [this, self = QPointer(this), turn = ++m_turn](int status, const QJsonObject& body)
                      {
                          if (!self || turn != m_turn)
                          {
                              return;
                          }

                          if (status == 200)
                          {
                              show(body.value(u"sessions").toArray());
                          }
                          else
                          {
                              m_state = m_rows.count() > 0 ? Shown : Failed;
                              m_problem = ServerReason::text(status, body.value(u"message").toString());
                          }

                          emit changed();

                          for (const Then& one : std::exchange(m_waiting, {}))
                          {
                              one(status == 200);
                          }
                      });
}

void SessionsList::show(const QJsonArray& sessions)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const auto ago = [&](const QJsonValue& v)
    {
        return MachinesModel::relativeTime(QDateTime::fromString(v.toString(), Qt::ISODate), now).toLower();
    };

    QList<QVariantMap> rows;

    for (const QJsonValue& v : sessions)
    {
        const QJsonObject s = v.toObject();
        const bool mine = s.value(u"current").toBool();
        const QString client = s.value(u"client").toString(), name = client.isEmpty() ? tr("Unknown program") : client;

        QStringList line
        {
            tr("From %1").arg(s.value(u"address").toString()), tr("used %1").arg(ago(s.value(u"last_used"))),
            tr("signed in %1").arg(ago(s.value(u"created")))
        };

        if (s.value(u"method").toString() == u"sso")
        {
            line << tr("company sign-in");
        }

        rows << QVariantMap
        {
            {
                "key",
                s.value(u"id").toString()
            },
            {
                "text",
                mine ? tr("%1 (this one)").arg(name) : name
            },
            {
                "line",
                line.join(QStringLiteral(" · "))
            },
            {
                "whyNot",
                mine ? tr("This is the session you use. Sign out instead.") : QString()
            }
        };
    }

    m_rows.put(rows);
    m_state = rows.isEmpty() ? Empty : Shown;
}

// Read again either way; what went wrong stays said until the next try.
void SessionsList::end(const QString& id)
{
    m_problem.clear();
    emit changed();
    m_client->request("DELETE", m_path + u'/' + id, {},
                      [this, self = QPointer(this), path = m_path](int status, const QJsonObject& body)
                      {
                          if (!self || path != m_path)
                          {
                              return;
                          }

                          if (status != 200)
                          {
                              m_problem = tr("The session was not ended. %1")
                                              .arg(ServerReason::text(status, body.value(u"message").toString()));
                          }

                          emit changed();
                          load();
                      });
}

} // namespace updraft::fleet_ui
