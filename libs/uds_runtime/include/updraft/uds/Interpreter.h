#pragma once
#include "updraft/uds_runtime/Export.h"
#include "updraft/uds/InstallLog.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/Program.h"
#include "updraft/uds/SystemContext.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace updraft::uds {

// One executed instruction, for debugging (`updraftctl run --trace`). Only produced when Host::wantsTrace().
struct TraceEvent {
    std::string file;            // script file name
    int line = 0;
    std::string kind;            // "op" | "if" (a condition: ok is its value) | "call" | "abort"
    std::string op;
    std::vector<std::string> args;   // expanded (output variables and labels raw)
    bool ok = true;
    std::string error;
    bool dryRun = false;
    int journalRowsBefore = 0, journalRowsAfter = 0;
    std::vector<std::pair<std::string, std::string>> changed;   // variables the instruction changed, new values
    std::map<std::string, std::string> vars;                    // all variables, only on a failing op (for --break-on-fail)
};

// UI/progress callbacks. The default implementation is headless: no output, message boxes answer with their
// mandatory /SD default, never cancelled. The setup wizard and the agent subclass it.
class UPDRAFT_UDS_RUNTIME_EXPORT Host {
public:
    virtual ~Host() = default;
    virtual bool wantsTrace() const { return false; }                                  // costs nothing unless true
    virtual void trace(const TraceEvent &) {}
    virtual void detail(const std::string &) {}                                         // DetailPrint and op notes
    virtual void progress(int /*opIndex*/, int /*opCount*/, const std::string & /*detail*/) {}
    virtual void prerequisite(const std::string & /*what*/) {}                          // its bundled installer runs next, before the first op
    // Progress inside the current op (the last progress() call), for ops that copy many or large files: `done` of
    // `total` bytes, now at `item`. At most every 100 ms, plus once at the end of the op.
    virtual void stepProgress(std::int64_t /*done*/, std::int64_t /*total*/, const std::string & /*item*/) {}
    virtual std::string messageBox(const std::string & /*type*/, const std::string & /*text*/, const std::string &sdDefault) { return sdDefault; }
    virtual bool cancelled() { return false; }                                          // polled between ops
    // Called before each op of an install, never inside one or during a rollback: a host may wait here (a paused
    // install holds between ops). cancelled() is asked right after it returns.
    virtual void betweenOps() {}
};

// Turns a host's progress() and stepProgress() calls into one fraction of the whole run, for any progress bar.
class OpProgress {
public:
    void op(int index, int count, const std::string &detail) { m_i = index; m_n = count > 0 ? count : 1; m_sub = 0; m_detail = detail; m_item.clear(); }
    void step(std::int64_t done, std::int64_t total, const std::string &item) { m_sub = total > 0 ? double(done) / double(total) : 0; m_item = item; }
    double fraction() const { const double f = (m_i + m_sub) / m_n; return f < 0 ? 0 : (f > 1 ? 1 : f); }
    int index() const { return m_i; }
    int count() const { return m_n; }
    const std::string &detail() const { return m_detail; }
    const std::string &item() const { return m_item; }      // the file being copied inside the current step, if any
private:
    int m_i = 0, m_n = 1;
    double m_sub = 0;
    std::string m_detail, m_item;
};

// Test/diagnostic hooks: prove that every op can be rolled back or recovered.
struct UPDRAFT_UDS_RUNTIME_EXPORT FaultInjection {
    int failAtOp = -1;               // op k runs, then reports a failure (normal rollback path)
    int crashAtOp = -1;              // "power loss" at op k: no rollback, the journal is left behind
    bool crashBeforeExecute = false; // with crashAtOp: die after the journal row is written, before the op runs
    std::vector<std::string> busyPaths;   // simulate files that are locked (running executables): they can be renamed but not overwritten or deleted
    int crashAtRow = -1;             // die right after journal row k (0-based, counted over the whole run) is written, before its effect
};

class OpRegistry;

struct UPDRAFT_UDS_RUNTIME_EXPORT RunOptions {
    // Op implementations to use; null = OpRegistry::shared() (the built-ins). Lets embedders add op modules.
    const OpRegistry *ops = nullptr;
    SystemContext system = SystemContext::host();
    std::string payloadDir;              // extracted package payload (File reads from here)
    std::string instDir;                 // overrides the script's InstallDir
    std::string mode = "install";        // install | upgrade | downgrade | repair | uninstall
    std::string language;                // LangString language ("de", "pt-br"); empty = English. Falls back de-AT -> de -> en -> first
    std::string prevVersion;
    std::string exeDir;
    std::string activation;              // $ACTIVATION: "online" or "offline" after license activation, else ""
    std::map<std::string, std::string> presetVars;   // values for declared `Var`s (custom page fields, --set); $VARS are expanded after InstallDir resolves
    std::vector<std::string> selectedSections;   // ids or names; used when `selectionGiven`
    bool selectionGiven = false;
    std::string backupDir;               // REQUIRED with a durable journalSink (backups must survive a reboot, and recovery
                                         // must find them again: use Journal::backupDirFor(stateDir, jobId)); default for
                                         // in-memory runs: <system.temp>/updraft-backup-<random>
    bool dryRun = false;
    bool silent = true;                  // ${Silent}
    bool autoRollback = true;            // on failure, replay the journal
    bool commitOnSuccess = true;         // false: keep the journal and backups after a successful run, so the caller can still
                                         // roll the whole install back (updraft-swap commits only once the new agent is healthy)
    bool allowForeignTarget = false;     // run a script compiled for another OS (tests / dry runs)
    std::int64_t maxSteps = 50'000'000;
    JournalSink *journalSink = nullptr;  // not owned; default: in memory
    Host *host = nullptr;                // not owned; default: headless
    FaultInjection fault;
};

struct UPDRAFT_UDS_RUNTIME_EXPORT RunResult {
    bool ok = false;
    bool cancelled = false;
    bool crashed = false;                // injected crash fired (journal left behind)
    bool quit = false;                   // script ended with Quit
    bool rebootRequired = false;         // a locked file could only be replaced/removed after a restart (or RebootRequired ran)
    std::string error;
    std::string errorFile;
    int errorLine = 0;
    bool rolledBack = false;
    RollbackReport rollback;
    int opsExecuted = 0;
    int journalRows = 0;                 // rows written (for crash-point sweeps)
    InstallLog installLog;   // what the run installed (persist it on success)
    std::vector<std::string> warnings;
    // Steps only the user can finish, offered after a successful run (the wizard shows a button, silent runs log
    // them): "default-apps <ms-settings URL>" = choose this program as the default in Windows Settings.
    std::vector<std::string> followUps;
};

// One `Requires` line as this machine meets it (Interpreter::checkRequirements).
struct RequirementStatus {
    std::string kind;        // os | diskspace | memory | runtime | command | check
    std::string what;        // "Windows 10.0.19041 or later", "500 MB free on C:\\...", "vcredist-x64 14.38"
    bool met = false;
    bool willInstall = false;   // unmet, but the package carries an installer for it (run before the first op)
    std::string found;       // what is there now ("13.0", "120 MB free", "not found")
    std::string message;     // for the user when unmet
};

class UPDRAFT_UDS_RUNTIME_EXPORT Interpreter {
public:
    // Every `Requires` of the script against this machine; installs nothing. A run checks them again itself.
    static std::vector<RequirementStatus> checkRequirements(const Program &program, const RunOptions &options, std::string *err = nullptr);
    // Install / upgrade / downgrade / repair: .onInit -> mode callback -> selected sections -> .onInstSuccess.
    static RunResult run(const Program &program, const RunOptions &options);
    // Uninstall: un.onInit -> un.onUninstall -> remove everything in `log` (reverse order) -> un.onUninstSuccess.
    static RunResult uninstall(const Program &program, const InstallLog &log, const RunOptions &options);

    // Modify (change which sections are installed), in one journaled run, so a failure puts everything back:
    // .onInit -> for each section in `remove` (last first): function `un.<id>` if the script has one, then the log
    // entries that section installed, in reverse -> each section in `add` -> .onModifySuccess.
    // The result's installLog is the new complete log (what is left of `log` plus what was added).
    static RunResult modify(const Program &program, const InstallLog &log, const std::vector<std::string> &remove, const std::vector<std::string> &add,
                            const RunOptions &options);

    // Runs a custom page's validate function against options.presetVars. It may only read (the compiler enforces it).
    // Returns an empty string when the page is accepted, else the text it passed to Abort (or the script error).
    static std::string checkPage(const Program &program, const RunOptions &options, const std::string &function);

    // Expands script text ($INSTDIR/data, ${NAME}) the way a run with these options would, for showing it; nothing
    // runs. Returns `text` unchanged (and sets *err) if it cannot be expanded.
    static std::string expandText(const Program &program, const RunOptions &options, const std::string &text, std::string *err = nullptr);

    // The directory a run would install into (options.instDir or the script's InstallDir, expanded); empty + *err on failure.
    static std::string defaultInstallDir(const Program &program, const RunOptions &options, std::string *err);

    // Ops declared in the compile-time table without a runtime implementation (must be empty).
    static std::vector<std::string> missingImplementations(const OpRegistry *ops = nullptr);

private:
    static RunOptions readOnly(const RunOptions &options);
};

} // namespace updraft::uds
