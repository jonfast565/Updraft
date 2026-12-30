// +--------------------------------------------------------------------------------------------------+
// | File:        SwapDir.h                                                                           |
// | Description: Files of a swap directory.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/swap/Export.h"
#include "updraft/swap/SwapPlan.h"
#include "updraft/swap/SwapState.h"

#include <optional>
#include <string>

namespace updraft::selfswap
{

// Agent self-update hand-off. The agent cannot safely replace and restart itself, so it writes a plan into
// <stateDir>/swap/, starts `updraft-swap` (a copy that lives in that directory, never in the directory being replaced),
// and exits. The helper:
//
//   planned -> waiting      wait for the old agent process to exit
//           -> installing   the normal journaled install into the real directory (durable file journal, NOT committed)
//           -> starting     run the restart command; the new agent writes `confirmed` once it has stayed up long enough
//           -> committed    confirmed: commit the journal (drop backups)                          [terminal]
//   failure / no confirmation:
//           -> rollingBack  stop the agent, replay the journal (back to the old version), restart [-> rolledBack,
//           terminal]
//   waiting timed out       -> failed: nothing was changed                                          [terminal]
//
// Every transition is written (fsync'd) before it happens, so running the helper again on the same directory resumes
// from the recorded phase: that is the crash recovery. The rollback is owned by the helper alone.
// selfswap, not swap: a namespace named swap clashes with Qt's unqualified swap under `using namespace updraft` on
// MSVC.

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

    // Updates by the system's own installer only, which goes by the ending: "msi" or "deb".
    std::string newPackage(const std::string& format) const { return path + "/new." + format; }

    std::string previousPackage(const std::string& format) const { return path + "/previous." + format; }

    // Beside this directory, so that it stays for whoever looks into a failure.
    std::string packageLog(const std::string& format, bool goingBack) const;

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

} // namespace updraft::selfswap
