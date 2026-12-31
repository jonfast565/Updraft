#include "updraft/console_core/ResultsWatcher.h"

#include "updraft/fleet_forms/ResultsSink.h"

#include <QPointer>

#include <algorithm>

namespace updraft::fleet_ui
{

results::Collector::Get ResultsWatcher::requests(QtFleetClient* client)
{
    return [client = QPointer<QtFleetClient>(client)](const std::string& path, results::Collector::Reply done)
    {
        if (client)
        {
            client->get(path, std::move(done));
        }
        else
        {
            done(0, {});
        }
    };
}

results::Collector::Automatic ResultsWatcher::whoApproved(QtFleetClient* client)
{
    return [client = QPointer<QtFleetClient>(client)](const std::string& command, const base::Json& envelope)
    {
        return client && client->automatic(command, envelope);
    };
}

ResultsWatcher::ResultsWatcher(QtFleetClient* client, ResultsSink* sink, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_sink(sink),
      m_timer(client)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(kPollMs);
    connect(&m_timer, &LiveTimer::timeout, this, &ResultsWatcher::round);

    const auto onKeysChanged = [this]
    {
        if (m_collector)
        {
            m_collector->openAgain();
            round();
        }
    };

    connect(client, &QtFleetClient::keysChanged, this, onKeysChanged);
}

void ResultsWatcher::watch(const QStringList& commands)
{
    m_plan = nullptr;
    m_timer.stop();
    m_collector.reset();

    if (commands.isEmpty())
    {
        return m_sink->clear(QStringLiteral("Nothing to show yet."), ResultsSink::Blank::Nothing);
    }

    m_sink->clear(QStringLiteral("Asking the fleet server…"), ResultsSink::Blank::Asking);

    QStringList topics;

    for (const QString& c : commands.first(std::min<qsizetype>(commands.size(), 20)))
    {
        topics << QStringLiteral("command:") + c;
    }

    m_timer.setTopics(topics);

    results::Collector::Request request;

    for (const QString& c : commands)
    {
        request.commands.push_back(c.toStdString());
    }

    begin(std::move(request));
}

void ResultsWatcher::watchRollout(Plan plan)
{
    m_timer.stop();
    m_collector.reset();
    m_sink->clear(QStringLiteral("Asking the fleet server…"), ResultsSink::Blank::Asking);
    m_plan = std::move(plan);
    m_timer.setTopics({ QStringLiteral("fleet"), QStringLiteral("commands") });
    round();
}

void ResultsWatcher::begin(results::Collector::Request r)
{
    m_collector = std::make_unique<results::Collector>(requests(m_client), std::move(r), whoApproved(m_client));

    const auto show = [this]
    {
        m_sink->setReport(m_collector->report(), m_collector->texts(), QString::fromStdString(m_collector->problem()));
    };

    m_collector->onChanged = show;

    m_collector->onRound = [this, show]
    {
        show();

        const auto& report = m_collector->report();
        const bool over = m_collector->refused() ||
                          (!m_plan && report.complete() && !report.rows.empty() && m_collector->problem().empty());

        if (m_collector->refused())
        {
            m_sink->clear(QString::fromStdString("Nothing to show: " + m_collector->problem() + "."),
                          ResultsSink::Blank::Refused);
        }

        if (!over)
        {
            m_timer.start();
        }
    };

    m_collector->poll();
}

void ResultsWatcher::round()
{
    if (!m_plan)
    {
        if (m_collector)
        {
            m_collector->poll();
        }

        return;
    }

    const auto plan = m_plan();

    if (!plan || !plan->started())
    {
        return m_sink->clear(QStringLiteral("No ring of this rollout is approved yet."), ResultsSink::Blank::Nothing);
    }

    if (m_collector && plan->revision == m_revision)
    {
        m_collector->poll();
        return;
    }

    m_revision = plan->revision;
    begin({ {}, plan, true });
}

} // namespace updraft::fleet_ui
