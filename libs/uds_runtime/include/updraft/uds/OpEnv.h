// +--------------------------------------------------------------------------------------------------+
// | File:        OpEnv.h                                                                             |
// | Description: What a script operation works with: options, program, journal, variables, install   |
// |              log and warnings.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Host.h"
#include "updraft/uds/InstallLogEntry.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/OpOutcome.h"
#include "updraft/uds/PackagedFiles.h"
#include "updraft/uds/Program.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/Undo.h"
#include "updraft/uds_runtime/Export.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::uds
{

using Vars = std::map<std::string, std::string>; // upper-case name -> value

class UPDRAFT_UDS_RUNTIME_EXPORT OpEnv
{
public:
    OpEnv(const RunOptions& o, const Program& p, Host& h, Journal& j, const SystemContext& s, Vars& v, InstallLog& log)
        : opt(o),
          prog(p),
          host(h),
          journal(j),
          sys(s),
          vars(v),
          installLog(log),
          m_packaged(s.sysRoot.empty() ? PackagedFiles::ofThisSystem() : PackagedFiles::none())
    {}

    const RunOptions& opt;
    const Program& prog;
    Host& host;
    Journal& journal;
    SystemContext sys;
    Vars& vars;
    InstallLog& installLog;
    bool dry = false;
    std::string os;  // target OS of the running script (selects env backends)
    int opIndex = 0; // index of the op being executed (fault injection)
    bool crashed = false;
    int rows = 0; // journal rows written so far (fault injection by row)
    std::vector<std::string> warnings;
    std::vector<std::string>
        // old copies that go after a restart: told in one line at the end, an update of a running program has dozens
        inUse;
    std::vector<std::string> followUps; // see RunResult::followUps
    std::string currentSection;         // set while a section runs

    std::string var(const std::string& upper) const
    {
        const auto it = vars.find(upper);

        return it == vars.end() ? std::string() : it->second;
    }

    void setVar(const std::string& upper, const std::string& value) { vars[upper] = value; }

    std::string outDir() const { return var("OUTDIR"); }

    // Normalised, absolute (relative paths resolve against $OUTDIR), cleaned.
    std::string path(const std::string& p) const;

    // Write-ahead journal entry. Returns false when the run must stop right now (journal failure or
    // an injected crash); the op then returns abortOutcome().
    bool record(const std::string& op, const std::vector<std::string>& args, const Undo::List& undo,
                bool irreversible = false);
    void done();
    OpOutcome abortOutcome() const;
    // Undo action list item for a file that is about to be created/overwritten. Backs the old file up.
    bool protectFile(const std::string& path, Undo::List* undo, std::string* err);
    // Undo items that remove the directories this op will create (top-down order), each once.
    void addDirUndo(const std::string& dir, Undo::List* undo, std::vector<std::string>* created) const;
    // Journal + backups for "write or create this file". Returns false (with `out` filled) on failure/crash.
    bool beginWrite(const std::string& op, const std::vector<std::string>& args, const std::string& path, bool* existed,
                    OpOutcome* out);

    void logInstall(const std::string& kind, const std::string& target, const std::string& meta = {})
    {
        installLog.push_back({ kind, target, meta, currentSection });
    }

    void note(const std::string& s) { host.detail(s); }

    void stepProgress(std::int64_t done, std::int64_t total, const std::string& item)
    {
        host.stepProgress(done, total, item);
    }

    std::string payloadDir() const; // extracted package payload; "" when none was given
    // Locked files (running executables): they can be renamed out of the way but not overwritten or deleted.
    bool isBusy(const std::string& p) const;
    // Whether p (any slashes) is the install folder or in it. Such an entry is this product's own, also when an
    // earlier version made it, so an upgrade records it again.
    bool insideInstDir(const std::string& p) const;

    // Which files are a system package's, and so not for a script to change.
    PackagedFiles& packaged() { return opt.packaged ? *opt.packaged : m_packaged; }

    // First unused "<path>.updraft-old-<n>" name for moving a locked file aside.
    static std::string asideName(const std::string& p);
    // Delete a file that was moved aside; when it is still locked, keep it in the install log (`pending_delete`),
    // ask the OS to remove it at the next restart and flag REBOOT_REQUIRED.
    void deferCleanup(const std::string& aside);

private:
    PackagedFiles m_packaged;
    int lastSeq = 0;
    std::vector<std::string> pendingDirs; // directories created by beginWrite(), logged once the op completes
    std::string journalError;
};

} // namespace updraft::uds
