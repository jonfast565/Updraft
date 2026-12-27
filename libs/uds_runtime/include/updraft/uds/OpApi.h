// +--------------------------------------------------------------------------------------------------+
// | File:        OpApi.h                                                                             |
// | Description: What script operations share: removals written to the journal, and the way each     |
// |              system keeps environment variables.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/EnvBackend.h"
#include "updraft/uds/InstallLogEntry.h"
#include "updraft/uds/OpEnv.h"
#include "updraft/uds/OpOutcome.h"
#include "updraft/uds/Undo.h"
#include "updraft/uds_runtime/Export.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::uds
{

// Journaled removal shared by Delete and the auto-uninstaller (files and symlinks; missing = success).
UPDRAFT_UDS_RUNTIME_EXPORT bool removePathJournaled(OpEnv& env, const std::string& op, const std::string& path,
                                                    std::string* err, OpOutcome* crash);

// rmdir that only succeeds on empty directories; non-empty is reported through *nonEmpty (not an error).
UPDRAFT_UDS_RUNTIME_EXPORT bool removeEmptyDirJournaled(OpEnv& env, const std::string& path, bool* nonEmpty,
                                                        std::string* err, OpOutcome* crash);

UPDRAFT_UDS_RUNTIME_EXPORT void forgetInstalled(OpEnv& env, const std::string& path);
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
