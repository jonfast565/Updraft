// +--------------------------------------------------------------------------------------------------+
// | File:        StateJournalSink.h                                                                  |
// | Description: Adapter (GoF): stores journal rows in the state database.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/state/StateDb.h"
#include "updraft/uds/JournalEntry.h"
#include "updraft/uds/JournalSink.h"
#include "updraft/uds/RollbackReport.h"
#include "updraft/uds_persist/Export.h"

namespace updraft::uds
{

// Adapter (GoF): stores journal rows in the state database. A durable sink: its backups must be durable too.
class UPDRAFT_UDS_PERSIST_EXPORT StateJournalSink : public JournalSink
{
public:
    StateJournalSink(StateDb* db, int jobId)
        : m_db(db),
          m_job(jobId)
    {}

    bool append(const JournalEntry& e) override
    {
        return m_db->appendJournal(m_job, e.seq, e.op, e.argsJson, e.undoJson, e.status);
    }

    bool setStatus(int seq, const std::string& s) override { return m_db->setJournalStatus(m_job, seq, s); }

    std::vector<JournalEntry> load() const override;

    bool clear() override { return m_db->clearJournal(m_job); }

    bool durable() const override { return true; }

private:
    StateDb* m_db;
    int m_job;
};

// Crash recovery: replay the journal of an unfinished job from the database (idempotent).
UPDRAFT_UDS_PERSIST_EXPORT RollbackReport recoverJob(StateDb* db, int jobId, const std::string& backupDir);

} // namespace updraft::uds
