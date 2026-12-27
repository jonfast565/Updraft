// +--------------------------------------------------------------------------------------------------+
// | File:        StateDbReportStore.h                                                                |
// | Description: The report outbox's store: the reports table of the agent's state db.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/ReportOutbox.h"
#include "updraft/state/StateDb.h"

namespace updraft::agent
{

// The report outbox's store: the reports table of the agent's state db.
class StateDbReportStore final : public ReportOutbox::Store
{
public:
    explicit StateDbReportStore(StateDb& db)
        : m_db(db)
    {}

    void add(const std::string& record, int cap) override { m_db.queueReport(record, cap); }

    std::vector<std::pair<std::int64_t, std::string>> oldest(int limit) const override
    {
        return m_db.pendingReports(limit);
    }

    void drop(const std::vector<std::int64_t>& ids) override { m_db.dropReports(ids); }

    int count() const override { return m_db.pendingReportCount(); }

private:
    StateDb& m_db;
};

} // namespace updraft::agent
