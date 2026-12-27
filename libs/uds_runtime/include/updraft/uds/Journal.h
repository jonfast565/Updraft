// +--------------------------------------------------------------------------------------------------+
// | File:        Journal.h                                                                           |
// | Description: Write-ahead journal: an entry (with all undo data) is stored *before* the operation |
// |              runs, so a crash at any point can be repaired.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/JournalEntry.h"
#include "updraft/uds/JournalSink.h"
#include "updraft/uds/RollbackReport.h"
#include "updraft/uds/Undo.h"
#include "updraft/uds_runtime/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// Write-ahead journal: an entry (with all undo data) is stored *before* the operation runs, so a
// crash at any point can be repaired. Status: pending -> done | irreversible, then undone.
class UPDRAFT_UDS_RUNTIME_EXPORT Journal
{
public:
    // The sink is borrowed, not owned: the caller (session, test, agent) decides its lifetime.
    Journal(JournalSink& sink, std::string backupDir);

    // Persist an entry first, then let the caller execute the op. Returns the sequence number, or 0 on failure.
    int begin(const std::string& op, const std::vector<std::string>& args, const Undo::List& undo,
              bool irreversible = false);
    void markDone(int seq);

    int lastSeq() const { return m_seq; }

    int entryCount() const { return m_seq; }

    std::string newBackupPath(const std::string& hint); // unique path inside the backup dir (created lazily)

    const std::string& backupDir() const { return m_backupDir; }

    // Applies undo actions in reverse order. Best effort: a failing action is reported and the
    // rest still run. Backups are deleted only when everything was restored.
    RollbackReport rollback();
    // Run finished successfully: forget the journal and delete the backups.
    void commit();

    // Where the agent keeps a job's backups: <stateDir>/backup/job-<id>. Must be on persistent storage.
    static std::string backupDirFor(const std::string& stateDir, int jobId)
    {
        return stateDir + "/backup/job-" + std::to_string(jobId);
    }

    // "op args" as a rollback report names an entry.
    static std::string describe(const JournalEntry& e);

private:
    // Takes back one entry, its last action first; false, and the reasons in the report, when some of it failed.
    static bool undo(const JournalEntry& entry, RollbackReport* report);

    JournalSink& m_sink;
    std::string m_backupDir;
    int m_seq = 0;
    int m_backupCounter = 0;
};

} // namespace updraft::uds
