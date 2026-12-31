// +--------------------------------------------------------------------------------------------------+
// | File:        ResultsWatcher.h                                                                    |
// | Description: Asks the server for the results of one set of commands, or of a staged rollout,     |
// |              until every machine has finished, and hands them on.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ResultsSink.h"
#include "updraft/results/Collector.h"
#include "updraft/rollout/Plan.h"

namespace updraft::fleet_ui
{

// Asks the server for the results of one set of commands, or of a staged rollout, until every machine has finished, and
// hands them on. A rollout's plan is read again each time, so a ring approved meanwhile is in.
class UPDRAFT_CONSOLE_CORE_EXPORT ResultsWatcher : public QObject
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
