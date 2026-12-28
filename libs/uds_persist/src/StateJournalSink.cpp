#include "updraft/uds/StateJournalSink.h"

#include "updraft/uds/Journal.h"

namespace updraft::uds
{

std::vector<JournalEntry> StateJournalSink::load() const
{
    std::vector<JournalEntry> out;

    for (const JournalRow& r : m_db->journal(m_job))
    {
        out.push_back({ r.jobId, r.seq, r.op, r.argsJson, r.undoJson, r.status });
    }

    return out;
}

RollbackReport recoverJob(StateDb* db, int jobId, const std::string& backupDir)
{
    StateJournalSink sink(db, jobId);
    Journal journal(sink, backupDir);

    return journal.rollback();
}

} // namespace updraft::uds
