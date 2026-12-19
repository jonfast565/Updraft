#pragma once
#include "updraft/uds_runtime/Export.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/QtStrings.h"

#include <QJsonArray>
#include "updraft/uds/Undo.h"
#include <QJsonObject>
#include <QMap>
#include <functional>
#include <memory>

namespace updraft::uds {

struct OpOutcome {
    bool ok = true;
    QString error;
    int jump = -1;          // index of the label argument to jump to (-1 = fall through)
    bool crash = false;     // injected crash: stop without rollback
    static OpOutcome fail(const QString &m) { OpOutcome o; o.ok = false; o.error = m; return o; }
    static OpOutcome jumpTo(int arg) { OpOutcome o; o.jump = arg; return o; }
};

struct OpArgs {
    QStringList a;                          // interpolated (output variables and labels are raw)
    QMap<QString, QStringList> flags;
    QJsonValue data;                        // File: resolved entries
    bool flag(const QString &n) const { return flags.contains(n); }
    QString flagValue(const QString &n) const { return flags.value(n).value(0); }
};

class UPDRAFT_UDS_RUNTIME_EXPORT OpEnv {
public:
    OpEnv(const RunOptions &o, const Program &p, Host &h, Journal &j, const SystemContext &s,
          QMap<QString, QString> &v, InstallLog &log)
        : opt(o), prog(p), host(h), journal(j), sys(s), vars(v), installLog(log) {}

    const RunOptions &opt;
    const Program &prog;
    Host &host;
    Journal &journal;
    SystemContext sys;
    QMap<QString, QString> &vars;
    InstallLog &installLog;
    bool dry = false;
    QString os;              // target OS of the running script (selects env backends)
    int opIndex = 0;         // index of the op being executed (fault injection)
    bool crashed = false;
    int rows = 0;            // journal rows written so far (fault injection by row)
    QStringList warnings;
    QStringList followUps;   // see RunResult::followUps

    QString var(const QString &upper) const { return vars.value(upper); }
    void setVar(const QString &upper, const QString &value) { vars.insert(upper, value); }
    QString outDir() const { return vars.value(QStringLiteral("OUTDIR")); }
    // Normalised, absolute (relative paths resolve against $OUTDIR), cleaned.
    QString path(const QString &p) const;

    // Write-ahead journal entry. Returns false when the run must stop right now (journal failure or
    // an injected crash); the op then returns abortOutcome().
    bool record(const QString &op, const QStringList &args, const Undo::List &undo, bool irreversible = false);
    void done();
    OpOutcome abortOutcome() const;
    // Undo action list item for a file that is about to be created/overwritten. Backs the old file up.
    bool protectFile(const QString &path, Undo::List *undo, QString *err);
    // Undo items that remove directories this op will create (top-down order).
    QStringList newDirs(const QString &dir) const;
    void addDirUndo(const QString &dir, Undo::List *undo, QStringList *created) const;
    // Journal + backups for "write or create this file". Returns false (with `out` filled) on failure/crash.
    bool beginWrite(const QString &op, const QStringList &args, const QString &path, bool *existed, OpOutcome *out);
    void logInstall(const QString &kind, const QString &target, const QString &meta = {}) { installLog.push_back({kind.toStdString(), target.toStdString(), meta.toStdString(), currentSection.toStdString()}); }
    QString currentSection;   // set while a section runs
    void note(const QString &s) { host.detail(s); }
    // Locked files (running executables): they can be renamed out of the way but not overwritten or deleted.
    bool isBusy(const QString &p) const;
    // First unused "<path>.updraft-old-<n>" name for moving a locked file aside.
    static QString asideName(const QString &p);
    // Delete a file that was moved aside; when it is still locked, keep it in the install log (`pending_delete`),
    // ask the OS to remove it at the next restart and flag REBOOT_REQUIRED.
    void deferCleanup(const QString &aside);

private:
    int lastSeq = 0;
    QStringList pendingDirs;   // directories created by beginWrite(), logged once the op completes
    QString journalError;
};

using OpImpl = std::function<OpOutcome(OpEnv &, const OpArgs &)>;

// Registry of op implementations (GoF Registry/Strategy). The engine looks ops up by name, so new op families
// (registry, shortcuts, services...) are added by registering a module — no engine change (Open/Closed).
class UPDRAFT_UDS_RUNTIME_EXPORT OpRegistry {
public:
    using Module = std::function<void(OpRegistry &)>;
    void add(const QString &name, OpImpl impl);                 // case-insensitive
    void addModule(const Module &m) { m(*this); }
    const OpImpl *find(const QString &name) const;
    QStringList names() const;
    // Process-wide default: all built-in ops. Extension libraries may add to a copy (OpRegistry is a value type).
    static OpRegistry builtin();
    static const OpRegistry &shared();
private:
    QMap<QString, OpImpl> m_ops;
};

// Journaled removal shared by Delete and the auto-uninstaller (files and symlinks; missing = success).
UPDRAFT_UDS_RUNTIME_EXPORT bool removePathJournaled(OpEnv &env, const QString &op, const QString &path, QString *err, OpOutcome *crash);
// rmdir that only succeeds on empty directories; non-empty is reported through *nonEmpty (not an error).
UPDRAFT_UDS_RUNTIME_EXPORT bool removeEmptyDirJournaled(OpEnv &env, const QString &path, bool *nonEmpty, QString *err, OpOutcome *crash);
UPDRAFT_UDS_RUNTIME_EXPORT void forgetInstalled(OpEnv &env, const QString &path);

// Strategy for persistent environment changes (PATH entries / variables). One implementation per OS family;
// POSIX snippet files ship in this library, the Windows registry backend arrives with M3 via registerEnvBackend().
class UPDRAFT_UDS_RUNTIME_EXPORT EnvBackend {
public:
    virtual ~EnvBackend() = default;
    virtual bool changePath(OpEnv &env, const QString &how /*append|prepend|remove*/, const QString &scope, const QString &dir, QString *err) = 0;
    virtual bool changeVar(OpEnv &env, bool set, const QString &scope, const QString &name, const QString &value, QString *err) = 0;
};
using EnvBackendFactory = std::function<std::unique_ptr<EnvBackend>()>;
UPDRAFT_UDS_RUNTIME_EXPORT void registerEnvBackend(const QString &os, EnvBackendFactory factory);   // os: windows | macos | linux
UPDRAFT_UDS_RUNTIME_EXPORT std::unique_ptr<EnvBackend> makeEnvBackend(const QString &os);           // nullptr if none registered

// Convenience wrappers used by ops and the uninstaller: pick the backend for env.os.
UPDRAFT_UDS_RUNTIME_EXPORT bool envPathChange(OpEnv &env, const QString &how, const QString &scope, const QString &dir, QString *err);
UPDRAFT_UDS_RUNTIME_EXPORT bool envVarChange(OpEnv &env, bool set, const QString &scope, const QString &name, const QString &value, QString *err);

// Strategy per install-log kind, used by the automatic uninstaller. M3 adds kinds (reg, shortcut, service...) by
// registering a replayer; the engine's uninstall loop never changes. `deferred` entries run after all others,
// longest target first (directories must be removed bottom-up).
// Qt view of one install-log entry, for replayers whose bodies are still Qt.
struct QtLogEntry {
    QString kind, target, meta, section;
    explicit QtLogEntry(const InstallLogEntry &e)
        : kind(QString::fromStdString(e.kind)), target(QString::fromStdString(e.target)), meta(QString::fromStdString(e.meta)),
          section(QString::fromStdString(e.section)) {}
};
using LogReplayFn = std::function<void(OpEnv &env, const InstallLogEntry &entry, QStringList &warnings, bool &crash)>;
UPDRAFT_UDS_RUNTIME_EXPORT void registerLogReplayer(const QString &kind, LogReplayFn fn, bool deferred = false);

} // namespace updraft::uds
