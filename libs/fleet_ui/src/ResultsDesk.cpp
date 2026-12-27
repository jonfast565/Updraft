#include "updraft/fleet_ui/ResultsDesk.h"
#include "updraft/fleet_ui/FleetEvents.h"
#include "updraft/fleet_ui/SentCommand.h"

#include <algorithm>
#include <QJsonArray>

namespace updraft::fleet_ui
{

ResultsDesk::ResultsDesk(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client)
{
    connect(m_client, &QtFleetClient::commandsChanged, this, &ResultsDesk::lookForComplete);
}

void ResultsDesk::open(const QStringList& commands, const QStringList& machines)
{
    const QString script = m_names && commands.size() == 1 ? m_names->of(commands.first()) : QString();
    if (m_show)
    {
        m_show({ commands, machines, {}, script.isEmpty() ? script : tr("Script: %1").arg(script) });
    }
}

void ResultsDesk::openRollout(const QString& id)
{
    if (m_show)
    {
        m_show(
        {
            {},
            {},
            [this, id]
            {
                return m_plans ? m_plans(id) : std::nullopt;
            }
        });
    }
}

bool ResultsDesk::targets(const QJsonObject& command, const QJsonObject& machine)
{
    const QJsonObject t = command.value(u"targets").toObject();

    if (t.value(u"all").toBool() || t.value(u"machines").toArray().contains(machine.value(u"id")))
    {
        return true;
    }

    const QJsonArray groups = t.value(u"host_groups").toArray();
    for (const QJsonValue& g : machine.value(u"host_groups").toArray())
    {
        if (groups.contains(g))
        {
            return true;
        }
    }

    return false;
}

QList<ResultsDesk::Shared> ResultsDesk::shared(const QStringList& machines) const
{
    QList<QJsonObject> chosen;

    for (const QString& id : machines)
    {
        if (const QJsonObject m = m_client->machine(id); !m.isEmpty())
        {
            chosen << m;
        }
    }

    QList<Shared> out;

    for (const QJsonValue& v : m_client->commands())
    {
        const QJsonObject c = v.toObject();

        if (chosen.isEmpty() || !std::all_of(chosen.begin(), chosen.end(),
                                             [&c](const QJsonObject& m)
                                             {
                                                 return targets(c, m);
                                             }))
        {
            continue;
        }

        const QDateTime at = QDateTime::fromString(c.value(u"received").toString(), Qt::ISODate).toLocalTime();
        out << Shared
        {
            c.value(u"id").toString(),
            (m_names ? m_names->describe(c) : SentCommand::describe(c)) +
                QStringLiteral(", ") +
                QLocale().toString(at, QLocale::ShortFormat)
        };
    }

    return out;
}

int ResultsDesk::targeted(const QJsonObject& command) const
{
    if (std::exchange(m_round, m_client->round()) != m_client->round())
    {
        m_targeted.clear();
    }

    const QString id = command.value(u"id").toString();
    const auto it = m_targeted.constFind(id);
    return it != m_targeted.constEnd() ? *it : *m_targeted.insert(id, count(command.value(u"targets").toObject()));
}

int ResultsDesk::count(const QJsonObject& targets) const
{
    const QJsonArray machines = m_client->machines(), groups = targets.value(u"host_groups").toArray(),
                     named = targets.value(u"machines").toArray();

    if (targets.value(u"all").toBool())
    {
        return int(qMax(machines.size(), named.size()));
    }

    if (groups.isEmpty())
    {
        return int(named.size());
    }

    QSet<QString> ids;

    for (const QJsonValue& m : named)
    {
        if (!m_client->machine(m.toString()).isEmpty())
        {
            ids.insert(m.toString());
        }
    }

    for (const QJsonValue& m : machines)
    {
        for (const QJsonValue& g : m[u"host_groups"].toArray())
        {
            if (groups.contains(g))
            {
                ids.insert(m[u"id"].toString());
            }
        }
    }

    return int(qMax(ids.size(), named.size()));
}

bool ResultsDesk::looksComplete(const QJsonObject& c, int targeted)
{
    if (c.value(u"expired").toBool())
    {
        return true;
    }

    const int answered = c.value(u"applied").toInt() + c.value(u"refused").toInt() + c.value(u"failed").toInt() +
                         c.value(u"running").toInt();
    return answered >= targeted && c.value(u"running").toInt() == 0 && c.value(u"open").toInt() == 0;
}

// Only a push seen unfinished in this session is news when it finishes; what was over when the console started is not.
void ResultsDesk::lookForComplete()
{
    if (m_client->machines().isEmpty())
    {
        return;
    }

    for (const QJsonValue& v : m_client->commands())
    {
        const QJsonObject c = v.toObject();
        const QString id = c.value(u"id").toString();

        if (c.value(u"expired").toBool() && !m_waiting.contains(id))
        {
            continue;
        }

        const int n = targeted(c);

        if (n < 2)
        {
            continue;
        }

        if (!looksComplete(c, n))
        {
            m_waiting.insert(id);
        }
        else if (m_waiting.contains(id) && !m_counting.contains(id))
        {
            count(id);
        }
    }
}

// The list says it may be over; the outcomes themselves decide, and give the figures. The output is not asked for.
void ResultsDesk::count(const QString& command)
{
    auto c = std::make_shared<results::Collector>(
        ResultsWatcher::requests(m_client),
        results::Collector::Request
        {
            { command.toStdString() },
            std::nullopt,
            false
        });
    m_counting.insert(command, c);
    c->onRound = [this, command, collector = c.get()]
    {
        const bool over = collector->problem().empty() && collector->report().complete();
        if (over)
        {
            m_waiting.remove(command);
            emit notificationRaised(notice(command, collector->report()));
        }

        QMetaObject::invokeMethod(
            this,
            [this, command]
            {
                m_counting.remove(command);
            },
            Qt::QueuedConnection); // not from its own call
    };

    c->poll();
}

notify::Notification ResultsDesk::notice(const QString& command, const results::Report& r)
{
    const results::Summary s = r.summary();
    const bool good = s.count(results::Row::State::Succeeded) == s.machines;
    return
    {
        FleetEvents::kResults, QStringLiteral("done:%1").arg(command),
        QStringLiteral("%1: finished on %2 machines").arg(QString::fromStdString(r.title)).arg(s.machines),
        QString::fromStdString(s.outcomes()), good ? notify::Severity::Info : notify::Severity::Warning,
        QStringLiteral("results:%1").arg(command)
    };
}

} // namespace updraft::fleet_ui
