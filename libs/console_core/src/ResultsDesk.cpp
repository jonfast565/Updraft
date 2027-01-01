#include "updraft/console_core/ResultsDesk.h"

#include "updraft/console_core/FleetEvents.h"
#include "updraft/fleet_forms/SentCommand.h"

#include <QJsonArray>

#include <algorithm>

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
    if (!m_show)
    {
        return;
    }

    auto planOf = [this, id]
    {
        return m_plans ? m_plans(id) : std::nullopt;
    };

    m_show({ {}, {}, std::move(planOf) });
}

bool ResultsDesk::targets(const QJsonObject& command, const QJsonObject& machine)
{
    const QJsonObject value = command.value(u"targets").toObject();

    if (value.value(u"all").toBool() || value.value(u"machines").toArray().contains(machine.value(u"id")))
    {
        return true;
    }

    const QJsonArray groups = value.value(u"host_groups").toArray();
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
        if (const QJsonObject machine = m_client->machine(id); !machine.isEmpty())
        {
            chosen << machine;
        }
    }

    QList<Shared> out;

    for (const QJsonValue& v : m_client->commands())
    {
        const QJsonObject object = v.toObject();

        const auto matches = [&object](const QJsonObject& m)
        {
            return targets(object, m);
        };

        if (chosen.isEmpty() || !std::ranges::all_of(chosen, matches))
        {
            continue;
        }

        const QDateTime at = QDateTime::fromString(object.value(u"received").toString(), Qt::ISODate).toLocalTime();
        out << Shared
        {
            object.value(u"id").toString(),
            (m_names ? m_names->describe(object) : SentCommand::describe(object)) + QStringLiteral(", ") +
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
    const QJsonArray machines = m_client->machines();
    const QJsonArray groups = targets.value(u"host_groups").toArray();
    const QJsonArray named = targets.value(u"machines").toArray();

    if (targets.value(u"all").toBool())
    {
        return int(qMax(machines.size(), named.size()));
    }

    if (groups.isEmpty())
    {
        return int(named.size());
    }

    QSet<QString> ids;

    for (const QJsonValue& id : named)
    {
        if (!m_client->machine(id.toString()).isEmpty())
        {
            ids.insert(id.toString());
        }
    }

    const auto isTargeted = [&groups](const QJsonValue& group)
    {
        return groups.contains(group);
    };

    for (const QJsonValue& machine : machines)
    {
        const QJsonArray its = machine[u"host_groups"].toArray();
        if (std::ranges::any_of(its, isTargeted))
        {
            ids.insert(machine[u"id"].toString());
        }
    }

    return int(qMax(ids.size(), named.size()));
}

QStringList ResultsDesk::machinesOf(const QJsonObject& command) const
{
    QStringList ids;

    for (const QJsonValue& machine : m_client->machines())
    {
        if (targets(command, machine.toObject()))
        {
            ids << machine[u"id"].toString();
        }
    }

    return ids;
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
        const QJsonObject object = v.toObject();
        const QString id = object.value(u"id").toString();

        if (object.value(u"expired").toBool() && !m_waiting.contains(id))
        {
            continue;
        }

        const int n = targeted(object);

        if (n < 2)
        {
            continue;
        }

        if (!looksComplete(object, n))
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
    auto otherCollector = std::make_shared<results::Collector>(
        ResultsWatcher::requests(m_client),
        results::Collector::Request
        {
            { command.toStdString() },
            std::nullopt,
            false
        });

    m_counting.insert(command, otherCollector);

    otherCollector->onRound = [this, command, collector = otherCollector.get()]
    {
        const bool over = collector->problem().empty() && collector->report().complete();
        if (over)
        {
            m_waiting.remove(command);
            emit notificationRaised(notice(command, collector->report()));
        }

        auto stopCounting = [this, command]
        {
            m_counting.remove(command);
        };

        QMetaObject::invokeMethod(this, std::move(stopCounting),
                                  Qt::QueuedConnection); // not from its own call
    };

    otherCollector->poll();
}

notify::Notification ResultsDesk::notice(const QString& command, const results::Report& r)
{
    const results::Summary summary = r.summary();
    const bool good = summary.count(results::Row::State::Succeeded) == summary.machines;
    return
    {
        FleetEvents::kResults, QStringLiteral("done:%1").arg(command),
        QStringLiteral("%1: finished on %2 machines").arg(QString::fromStdString(r.title)).arg(summary.machines),
        QString::fromStdString(summary.outcomes()), good ? notify::Severity::Info : notify::Severity::Warning,
        QStringLiteral("results:%1").arg(command)
    };
}

} // namespace updraft::fleet_ui
