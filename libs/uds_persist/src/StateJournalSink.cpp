#include "updraft/uds/StateJournalSink.h"

namespace updraft::uds {

RollbackReport recoverJob(StateDb *db, int jobId, const QString &backupDir)
{
    StateJournalSink sink(db, jobId);
    Journal journal(sink, backupDir);
    return journal.rollback();
}

} // namespace updraft::uds
