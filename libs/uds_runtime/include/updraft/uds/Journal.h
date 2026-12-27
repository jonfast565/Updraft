#pragma once
#include "updraft/uds_runtime/Export.h"
#include "updraft/uds/Undo.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// One write-ahead journal row: an installer instruction and how to undo it.
struct UPDRAFT_UDS_RUNTIME_EXPORT JournalEntry
{
    int jobId = 0;
    int seq = 0;
    std::string op;
    std::string argsJson;
    std::string undoJson; // JSON array of undo actions, applied in reverse order
    std::string status;   // pending | done | undone | irreversible
};

// Where journal rows live: in memory (tests, dry runs) or in the StateDb (crash recovery).
// Storage abstraction (DIP): the runtime only knows this interface. Adapters live elsewhere (see StateJournalSink).
class UPDRAFT_UDS_RUNTIME_EXPORT JournalSink
{
public:
    virtual ~JournalSink() = default;
    virtual bool append(const JournalEntry& e) = 0;
    virtual bool setStatus(int seq, const std::string& status) = 0;
    virtual std::vector<JournalEntry> load() const = 0;
    virtual bool clear() = 0;

    virtual bool durable() const { return false; } // survives a crash/reboot (then backups must too)
};

class UPDRAFT_UDS_RUNTIME_EXPORT MemoryJournalSink : public JournalSink
{
public:
    bool append(const JournalEntry& e) override
    {
        m_entries.push_back(e);
        return true;
    }

    bool setStatus(int seq, const std::string& s) override
    {
        for (auto& e : m_entries)
        {
            if (e.seq == seq)
            {
                e.status = s;
                return true;
            }
        }

        return false;
    }

    std::vector<JournalEntry> load() const override { return m_entries; }

    bool clear() override
    {
        m_entries.clear();
        return true;
    }

private:
    std::vector<JournalEntry> m_entries;
};

struct UPDRAFT_UDS_RUNTIME_EXPORT RollbackReport
{
    bool ok = true; // every undo action applied
    int entriesUndone = 0;
    std::vector<std::string> warnings;
    std::vector<std::string> irreversible; // ops (Exec...) that cannot be undone and were left as they are
};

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
    JournalSink& m_sink;
    std::string m_backupDir;
    int m_seq = 0;
    int m_backupCounter = 0;
};

} // namespace updraft::uds
