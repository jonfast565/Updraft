#pragma once
#include "updraft/core/JournalTypes.h"
#include "updraft/uds_runtime/Export.h"
#include "updraft/uds/Undo.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace updraft::uds {

// Where journal rows live: in memory (tests, dry runs) or in the StateDb (crash recovery).
// Storage abstraction (DIP): the runtime only knows this interface. Adapters live elsewhere (see StateJournalSink).
class UPDRAFT_UDS_RUNTIME_EXPORT JournalSink {
public:
    virtual ~JournalSink() = default;
    virtual bool append(const JournalEntry &e) = 0;
    virtual bool setStatus(int seq, const QString &status) = 0;
    virtual QList<JournalEntry> load() const = 0;
    virtual bool clear() = 0;
    virtual bool durable() const { return false; }   // survives a crash/reboot (then backups must too)
};

class UPDRAFT_UDS_RUNTIME_EXPORT MemoryJournalSink : public JournalSink {
public:
    bool append(const JournalEntry &e) override { m_entries.append(e); return true; }
    bool setStatus(int seq, const QString &s) override
    {
        for (auto &e : m_entries) if (e.seq == seq) { e.status = s; return true; }
        return false;
    }
    QList<JournalEntry> load() const override { return m_entries; }
    bool clear() override { m_entries.clear(); return true; }
private:
    QList<JournalEntry> m_entries;
};

struct UPDRAFT_UDS_RUNTIME_EXPORT RollbackReport {
    bool ok = true;                 // every undo action applied
    int entriesUndone = 0;
    QStringList warnings;
    QStringList irreversible;       // ops (Exec...) that cannot be undone and were left as they are
};

// Write-ahead journal: an entry (with all undo data) is stored *before* the operation runs, so a
// crash at any point can be repaired. Status: pending -> done | irreversible, then undone.
class UPDRAFT_UDS_RUNTIME_EXPORT Journal {
public:
    // The sink is borrowed, not owned: the caller (session, test, agent) decides its lifetime.
    Journal(JournalSink &sink, QString backupDir);

    // Persist an entry first, then let the caller execute the op. Returns the sequence number, or 0 on failure.
    int begin(const QString &op, const QStringList &args, const Undo::List &undo, bool irreversible = false);
    void markDone(int seq);
    int lastSeq() const { return m_seq; }
    int entryCount() const { return m_seq; }

    QString newBackupPath(const QString &hint);   // unique path inside the backup dir (created lazily)
    const QString &backupDir() const { return m_backupDir; }

    // Applies undo actions in reverse order. Best effort: a failing action is reported and the
    // rest still run. Backups are deleted only when everything was restored.
    RollbackReport rollback();
    // Run finished successfully: forget the journal and delete the backups.
    void commit();

    // Where the agent keeps a job's backups: <stateDir>/backup/job-<id>. Must be on persistent storage.
    static QString backupDirFor(const QString &stateDir, int jobId) { return QStringLiteral("%1/backup/job-%2").arg(stateDir).arg(jobId); }

private:
    JournalSink &m_sink;
    QString m_backupDir;
    int m_seq = 0;
    int m_backupCounter = 0;
};

} // namespace updraft::uds
