#pragma once
#include "updraft/fleet_ui/LiveTimer.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/results/Collector.h"

namespace updraft::fleet_ui
{

// What shows results as they come in.
class UPDRAFT_FLEET_UI_EXPORT ResultsSink
{
public:
    enum class Blank
    {
        Nothing,
        Asking,
        Refused
    }; // why there is nothing yet
    virtual ~ResultsSink() = default;
    virtual void clear(const QString& why, Blank blank) = 0;
    virtual void setReport(const results::Report& report, std::shared_ptr<const results::TextStore> texts,
                           const QString& problem) = 0;
};

// Asks the server for the results of one set of commands, or of a staged rollout, until every machine has finished, and
// hands them on. A rollout's plan is read again each time, so a ring approved meanwhile is in.
class UPDRAFT_FLEET_UI_EXPORT ResultsWatcher : public QObject
{
    Q_OBJECT
public:
    static constexpr int kPollMs = 3000;
    using Plan = std::function<std::optional<rollout::Plan>()>;
    ResultsWatcher(QtFleetClient* client, ResultsSink* sink, QObject* parent = nullptr);
    void watch(const QStringList& commands); // empty stops
    void watchRollout(Plan plan);

    const results::Report* report() const { return m_collector ? &m_collector->report() : nullptr; }

    static results::Collector::Get requests(QtFleetClient* client);
    static results::Collector::Automatic whoApproved(QtFleetClient* client);

private:
    void begin(results::Collector::Request r);
    void round();
    QtFleetClient* m_client;
    ResultsSink* m_sink;
    Plan m_plan;
    std::int64_t m_revision = 0;
    std::unique_ptr<results::Collector> m_collector;
    LiveTimer m_timer;
};

} // namespace updraft::fleet_ui
