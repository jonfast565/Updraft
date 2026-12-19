#pragma once
#include "updraft/swap/Export.h"
#include "updraft/base/Json.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/SystemContext.h"
#include "updraft/core/JournalTypes.h"

#include <QFile>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

// Agent self-update hand-off. The agent cannot safely replace and restart itself, so it writes a plan into
// <stateDir>/swap/, starts `updraft-swap` (a copy that lives in that directory, never in the directory being replaced),
// and exits. The helper:
//
//   planned -> waiting      wait for the old agent process to exit
//           -> installing   the normal journaled install into the real directory (durable file journal, NOT committed)
//           -> starting     run the restart command; the new agent writes `confirmed` once it has stayed up long enough
//           -> committed    confirmed: commit the journal (drop backups)                          [terminal]
//   failure / no confirmation:
//           -> rollingBack  stop the agent, replay the journal (back to the old version), restart [-> rolledBack, terminal]
//   waiting timed out       -> failed: nothing was changed                                          [terminal]
//
// Every transition is written (fsync'd) before it happens, so running the helper again on the same directory resumes
// from the recorded phase: that is the crash recovery. The rollback is owned by the helper alone.
namespace updraft::swap {

enum class Phase { Planned, Waiting, Installing, Starting, Committed, RollingBack, RolledBack, Failed };
UPDRAFT_SWAP_EXPORT QString phaseName(Phase p);
UPDRAFT_SWAP_EXPORT std::optional<Phase> parsePhase(const QString &s);
UPDRAFT_SWAP_EXPORT bool isTerminal(Phase p);

struct UPDRAFT_SWAP_EXPORT SwapPlan {
    QString product, package, instDir, from, to, mode;
    qint64 agentPid = 0;                 // 0: do not wait (the caller guarantees it is gone)
    QStringList restartCommand;          // starts the (new or old) agent; empty = rely on the service manager
    QStringList stopCommand;             // stops the agent before a rollback; empty = none
    int waitExitMs = 60000;
    int confirmTimeoutMs = 180000;
    std::optional<uds::SystemContext> system;
    bool allowForeignTarget = false;
    QString sha256;               // of the package, from the signed manifest; the install refuses any other file

    QJsonObject toJson() const;
    static std::optional<SwapPlan> fromJson(const QJsonObject &o, QString *err);
};

struct UPDRAFT_SWAP_EXPORT SwapState {
    Phase phase = Phase::Planned;
    qint64 helperPid = 0;
    QString error;
    QList<InstallLogEntry> installLog;   // what the new version installed (the agent records it on `committed`)
    QStringList warnings;

    QJsonObject toJson() const;
    static SwapState fromJson(const QJsonObject &o);
};

// Files of a swap directory.
struct UPDRAFT_SWAP_EXPORT SwapDir {
    QString path;
    explicit SwapDir(QString p) : path(std::move(p)) {}
    static QString forStateDir(const QString &stateDir) { return stateDir + QStringLiteral("/swap"); }
    QString plan() const { return path + QStringLiteral("/plan.json"); }
    QString state() const { return path + QStringLiteral("/state.json"); }
    QString journal() const { return path + QStringLiteral("/journal.jsonl"); }
    QString backup() const { return path + QStringLiteral("/backup"); }
    QString confirmed() const { return path + QStringLiteral("/confirmed"); }   // written by the new agent
    QString helperCopy() const;                                                  // where the agent copies updraft-swap

    bool writePlan(const SwapPlan &p, QString *err) const;
    std::optional<SwapPlan> readPlan(QString *err) const;
    bool writeState(const SwapState &s, QString *err) const;                     // atomic + fsync
    std::optional<SwapState> readState() const;
    bool exists() const;
};

UPDRAFT_SWAP_EXPORT bool processAlive(qint64 pid);
UPDRAFT_SWAP_EXPORT QJsonObject systemToJson(const uds::SystemContext &s);
UPDRAFT_SWAP_EXPORT uds::SystemContext systemFromJson(const QJsonObject &o);
UPDRAFT_SWAP_EXPORT QJsonArray installLogToJson(const QList<InstallLogEntry> &log);
UPDRAFT_SWAP_EXPORT QList<InstallLogEntry> installLogFromJson(const QJsonArray &a);

// Durable journal for the helper (no database): one JSON object per line, fsync'd after every write.
class UPDRAFT_SWAP_EXPORT FileJournalSink : public uds::JournalSink {
public:
    explicit FileJournalSink(QString path) : m_path(std::move(path)) {}
    bool append(const uds::JournalEntry &e) override;
    bool setStatus(int seq, const std::string &status) override;
    std::vector<uds::JournalEntry> load() const override;
    bool clear() override;
    bool durable() const override { return true; }
private:
    bool writeLine(const base::Json &o);
    QString m_path;
};

// Test hooks: stop right after a phase has been recorded (as if the helper died there), or fault the install itself.
struct UPDRAFT_SWAP_EXPORT SwapFaults {
    std::optional<Phase> dieAfterRecording;
    int installCrashAtOp = -1;
    int installFailAtOp = -1;
};

class UPDRAFT_SWAP_EXPORT SwapRunner {
public:
    explicit SwapRunner(QString dir) : m_dir(std::move(dir)) {}
    void setFaults(const SwapFaults &f) { m_faults = f; }
    // Drives the swap from the recorded phase to a terminal one (or until a fault hook stops it). Returns the final state.
    SwapState run();
private:
    bool record(SwapState &s, Phase p);
    void runCommand(const QStringList &cmd, SwapState &s, const char *what);
    void rollBack(SwapState &s, const SwapPlan &plan);
    SwapDir m_dir;
    SwapFaults m_faults;
};

} // namespace updraft::swap
