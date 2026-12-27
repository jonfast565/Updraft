#pragma once
#include "updraft/uds_runtime/Export.h"
#include "updraft/uds/Interpreter.h"

#include "updraft/base/Json.h"
#include "updraft/uds/Undo.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace updraft::uds
{

struct OpOutcome
{
    bool ok = true;
    std::string error;
    int jump = -1;      // index of the label argument to jump to (-1 = fall through)
    bool crash = false; // injected crash: stop without rollback

    static OpOutcome fail(std::string m)
    {
        OpOutcome o;
        o.ok = false;
        o.error = std::move(m);
        return o;
    }

    static OpOutcome fail(const char* m) { return fail(std::string(m)); }

    static OpOutcome jumpTo(int arg)
    {
        OpOutcome o;
        o.jump = arg;
        return o;
    }
};

struct OpArgs
{
    std::vector<std::string> a; // interpolated (output variables and labels are raw)
    std::map<std::string, std::vector<std::string>> flags;
    base::Json data; // File: resolved entries

    bool flag(const std::string& n) const { return flags.count(n) > 0; }

    std::string flagValue(const std::string& n) const
    {
        const auto it = flags.find(n);
        return it == flags.end() || it->second.empty() ? std::string() : it->second.front();
    }

    std::string arg(std::size_t i) const { return i < a.size() ? a[i] : std::string(); } // "" past the end
};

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
          installLog(log)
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
        inUse; // old copies that go after a restart: told in one line at the end, an update of a running program has dozens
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
    // First unused "<path>.updraft-old-<n>" name for moving a locked file aside.
    static std::string asideName(const std::string& p);
    // Delete a file that was moved aside; when it is still locked, keep it in the install log (`pending_delete`),
    // ask the OS to remove it at the next restart and flag REBOOT_REQUIRED.
    void deferCleanup(const std::string& aside);

private:
    int lastSeq = 0;
    std::vector<std::string> pendingDirs; // directories created by beginWrite(), logged once the op completes
    std::string journalError;
};

using OpImpl = std::function<OpOutcome(OpEnv&, const OpArgs&)>;

// Registry of op implementations (GoF Registry/Strategy). The engine looks ops up by name, so new op families
// (registry, shortcuts, services...) are added by registering a module — no engine change (Open/Closed).
class UPDRAFT_UDS_RUNTIME_EXPORT OpRegistry
{
public:
    using Module = std::function<void(OpRegistry&)>;
    void add(const std::string& name, OpImpl impl); // case-insensitive

    void addModule(const Module& m) { m(*this); }

    const OpImpl* find(const std::string& name) const;
    std::vector<std::string> names() const; // lower case, sorted
    // Process-wide default: all built-in ops. Extension libraries may add to a copy (OpRegistry is a value type).
    static OpRegistry builtin();
    static const OpRegistry& shared();

private:
    std::map<std::string, OpImpl> m_ops;
};

// Journaled removal shared by Delete and the auto-uninstaller (files and symlinks; missing = success).
UPDRAFT_UDS_RUNTIME_EXPORT bool removePathJournaled(OpEnv& env, const std::string& op, const std::string& path,
                                                    std::string* err, OpOutcome* crash);
// rmdir that only succeeds on empty directories; non-empty is reported through *nonEmpty (not an error).
UPDRAFT_UDS_RUNTIME_EXPORT bool removeEmptyDirJournaled(OpEnv& env, const std::string& path, bool* nonEmpty,
                                                        std::string* err, OpOutcome* crash);
UPDRAFT_UDS_RUNTIME_EXPORT void forgetInstalled(OpEnv& env, const std::string& path);

// Strategy for persistent environment changes (PATH entries / variables). One implementation per OS family;
// POSIX snippet files ship in this library, the Windows registry backend arrives with M3 via registerEnvBackend().
class UPDRAFT_UDS_RUNTIME_EXPORT EnvBackend
{
public:
    virtual ~EnvBackend() = default;
    virtual bool changePath(OpEnv& env, const std::string& how /*append|prepend|remove*/, const std::string& scope,
                            const std::string& dir, std::string* err) = 0;
    virtual bool changeVar(OpEnv& env, bool set, const std::string& scope, const std::string& name,
                           const std::string& value, std::string* err) = 0;
    static bool validVarName(const std::string& name); // [A-Za-z_][A-Za-z0-9_]*
};

using EnvBackendFactory = std::function<std::unique_ptr<EnvBackend>()>;
UPDRAFT_UDS_RUNTIME_EXPORT void registerEnvBackend(const std::string& os,
                                                   EnvBackendFactory factory); // os: windows | macos | linux
UPDRAFT_UDS_RUNTIME_EXPORT std::unique_ptr<EnvBackend>
makeEnvBackend(const std::string& os); // nullptr if none registered

// Convenience wrappers used by ops and the uninstaller: pick the backend for env.os.
UPDRAFT_UDS_RUNTIME_EXPORT bool envPathChange(OpEnv& env, const std::string& how, const std::string& scope,
                                              const std::string& dir, std::string* err);
UPDRAFT_UDS_RUNTIME_EXPORT bool envVarChange(OpEnv& env, bool set, const std::string& scope, const std::string& name,
                                             const std::string& value, std::string* err);

// Strategy per install-log kind, used by the automatic uninstaller. M3 adds kinds (reg, shortcut, service...) by
// registering a replayer; the engine's uninstall loop never changes. `deferred` entries run after all others,
// longest target first (directories must be removed bottom-up).
using LogReplayFn =
    std::function<void(OpEnv& env, const InstallLogEntry& entry, std::vector<std::string>& warnings, bool& crash)>;
UPDRAFT_UDS_RUNTIME_EXPORT void registerLogReplayer(const std::string& kind, LogReplayFn fn, bool deferred = false);

} // namespace updraft::uds
