#pragma once
#include "updraft/state/StateDb.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds_persist/Export.h"

namespace updraft::uds {

// Adapter (GoF): stores journal rows in the SQLite state database. A durable sink: its backups must be durable too.
class UPDRAFT_UDS_PERSIST_EXPORT StateJournalSink : public JournalSink {
public:
    StateJournalSink(StateDb *db, int jobId) : m_db(db), m_job(jobId) {}
    bool append(const JournalEntry &e) override { return m_db->appendJournal(m_job, e.seq, e.op.toStdString(), e.argsJson.toStdString(), e.undoJson.toStdString(), e.status.toStdString()); }
    bool setStatus(int seq, const QString &s) override { return m_db->setJournalStatus(m_job, seq, s.toStdString()); }
    QList<JournalEntry> load() const override
    {
        QList<JournalEntry> out;
        for (const JournalRow &r : m_db->journal(m_job))
            out.append({r.jobId, r.seq, QString::fromStdString(r.op), QString::fromStdString(r.argsJson), QString::fromStdString(r.undoJson),
                        QString::fromStdString(r.status)});
        return out;
    }
    bool clear() override { return m_db->clearJournal(m_job); }
    bool durable() const override { return true; }
private:
    StateDb *m_db;
    int m_job;
};

// Crash recovery: replay the journal of an unfinished job from the database (idempotent).
UPDRAFT_UDS_PERSIST_EXPORT RollbackReport recoverJob(StateDb *db, int jobId, const QString &backupDir);

} // namespace updraft::uds
