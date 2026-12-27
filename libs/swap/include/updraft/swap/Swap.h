#pragma once
#include "updraft/swap/Export.h"
#include "updraft/base/Json.h"
#include "updraft/uds/InstallLog.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/SystemContext.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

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
// selfswap, not swap: a namespace named swap clashes with Qt's unqualified swap under `using namespace updraft` on MSVC.
namespace updraft::selfswap
{

enum class Phase
{
    Planned,
    Waiting,
    Installing,
    Starting,
    Committed,
    RollingBack,
    RolledBack,
    Failed
};

// The phase names written to state.json.
class UPDRAFT_SWAP_EXPORT Phases
{
public:
    static std::string name(Phase p);
    static std::optional<Phase> parse(std::string_view s);
    static bool isTerminal(Phase p);
};

struct UPDRAFT_SWAP_EXPORT SwapPlan
{
    std::string product, package, instDir, from, to, mode;
    std::int64_t agentPid = 0;               // 0: do not wait (the caller guarantees it is gone)
    std::vector<std::string> restartCommand; // starts the (new or old) agent; empty = rely on the service manager
    std::vector<std::string> stopCommand;    // stops the agent before a rollback; empty = none
    int waitExitMs = 60000;
    int confirmTimeoutMs = 180000;
    std::optional<uds::SystemContext> system;
    bool allowForeignTarget = false;
    std::string sha256; // of the package, from the signed manifest; the install refuses any other file

    base::Json toJson() const;
    static std::optional<SwapPlan> fromJson(const base::Json& o, std::string* err);
    static base::Json systemToJson(const uds::SystemContext& s);
    static uds::SystemContext systemFromJson(const base::Json& o);
};

struct UPDRAFT_SWAP_EXPORT SwapState
{
    Phase phase = Phase::Planned;
    std::int64_t helperPid = 0;
    std::string error;
    InstallLog installLog; // what the new version installed (the agent records it on `committed`)
    std::vector<std::string> warnings;

    base::Json toJson() const;
    static SwapState fromJson(const base::Json& o);
};

// Files of a swap directory.
struct UPDRAFT_SWAP_EXPORT SwapDir
{
    std::string path;

    explicit SwapDir(std::string p)
        : path(std::move(p))
    {}

    static std::string forStateDir(const std::string& stateDir) { return stateDir + "/swap"; }

    std::string plan() const { return path + "/plan.json"; }

    std::string state() const { return path + "/state.json"; }

    std::string journal() const { return path + "/journal.jsonl"; }

    std::string backup() const { return path + "/backup"; }

    std::string confirmed() const { return path + "/confirmed"; } // written by the new agent

    std::string helperCopy() const; // where the agent copies updraft-swap

    bool writePlan(const SwapPlan& p, std::string* err) const;
    std::optional<SwapPlan> readPlan(std::string* err) const;
    bool writeState(const SwapState& s, std::string* err) const; // atomic + fsync
    std::optional<SwapState> readState() const;
    bool exists() const;

private:
    static bool writeJsonDurable(const std::string& path, const base::Json& o, std::string* err);
    static std::optional<base::Json> readJson(const std::string& path);
};

// Durable journal for the helper (no database): one JSON object per line, fsync'd after every write.
class UPDRAFT_SWAP_EXPORT FileJournalSink : public uds::JournalSink
{
public:
    explicit FileJournalSink(std::string path)
        : m_path(std::move(path))
    {}

    bool append(const uds::JournalEntry& e) override;
    bool setStatus(int seq, const std::string& status) override;
    std::vector<uds::JournalEntry> load() const override;
    bool clear() override;

    bool durable() const override { return true; }

private:
    bool writeLine(const base::Json& o);
    std::string m_path;
};

// Test hooks: stop right after a phase has been recorded (as if the helper died there), or fault the install itself.
struct UPDRAFT_SWAP_EXPORT SwapFaults
{
    std::optional<Phase> dieAfterRecording;
    int installCrashAtOp = -1;
    int installFailAtOp = -1;
};

class UPDRAFT_SWAP_EXPORT SwapRunner
{
public:
    explicit SwapRunner(std::string dir)
        : m_dir(std::move(dir))
    {}

    void setFaults(const SwapFaults& f) { m_faults = f; }

    // Drives the swap from the recorded phase to a terminal one (or until a fault hook stops it). Returns the final state.
    SwapState run();

private:
    bool record(SwapState& s, Phase p);
    void runCommand(const std::vector<std::string>& cmd, SwapState& s, const char* what);
    void rollBack(SwapState& s, const SwapPlan& plan);
    bool trusted(SwapState* refused) const;
    // One step from the recorded phase; false when the run ends (terminal, a fault hook, or no record could be written).
    bool step(SwapState& s, const SwapPlan& plan);
    bool waitAndInstall(SwapState& s, const SwapPlan& plan);
    bool startAndConfirm(SwapState& s, const SwapPlan& plan);
    SwapDir m_dir;
    SwapFaults m_faults;
};

} // namespace updraft::selfswap
