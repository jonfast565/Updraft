// +--------------------------------------------------------------------------------------------------+
// | File:        RunOptions.h                                                                        |
// | Description: How a compiled script is to run: system, folders, mode, language, answers and       |
// |              chosen sections.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/FaultInjection.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/JournalSink.h"
#include "updraft/uds/PackagedFiles.h"
#include "updraft/uds/SystemContext.h"
#include "updraft/uds_runtime/Export.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace updraft::uds
{

class OpRegistry;

struct UPDRAFT_UDS_RUNTIME_EXPORT RunOptions
{
    // Op implementations to use; null = OpRegistry::shared() (the built-ins). Lets embedders add op modules.
    const OpRegistry* ops = nullptr;
    SystemContext system = SystemContext::host();
    std::string payloadDir;       // extracted package payload (File reads from here)
    std::string instDir;          // overrides the script's InstallDir
    std::string mode = "install"; // install | upgrade | downgrade | repair | uninstall
    std::string language; // LangString language ("de", "pt-br"); empty = English. Falls back de-AT -> de -> en -> first
    std::string prevVersion;
    std::string exeDir;
    std::string activation; // $ACTIVATION: "online" or "offline" after license activation, else ""
    std::map<std::string, std::string>
        // values for declared `Var`s (custom page fields, --set); $VARS are expanded after InstallDir resolves
        presetVars;
    std::vector<std::string> selectedSections; // ids or names; used when `selectionGiven`
    bool selectionGiven = false;
    std::string backupDir; // REQUIRED with a durable journalSink (backups must survive a reboot, and recovery
                           // must find them again: use Journal::backupDirFor(stateDir, jobId)); default for
                           // in-memory runs: <system.temp>/updraft-backup-<random>
    bool dryRun = false;
    bool silent = true;          // ${Silent}
    bool autoRollback = true;    // on failure, replay the journal
    bool commitOnSuccess = true; // false: keep the journal and backups after a successful run, so the caller can still
    // roll the whole install back (updraft-swap commits only once the new agent is healthy)
    bool allowForeignTarget = false; // run a script compiled for another OS (tests / dry runs)
    std::int64_t maxSteps = 50'000'000;
    JournalSink* journalSink = nullptr; // not owned; default: in memory
    Host* host = nullptr;               // not owned; default: headless
    PackagedFiles* packaged = nullptr;  // not owned; default: this system's, and none in a sandbox
    FaultInjection fault;
};

} // namespace updraft::uds
