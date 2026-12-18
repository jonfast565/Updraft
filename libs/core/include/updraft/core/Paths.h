#pragma once
#include "updraft/core/Export.h"
#include <QString>

namespace updraft {

// System scope: daemon running as root/SYSTEM managing machine-wide installs.
// User scope: per-user daemon or tray app with an embedded agent.
enum class Scope { System, User };

namespace paths {
UPDRAFT_CORE_EXPORT QString stateDir(Scope scope);   // SQLite db, journal backups
UPDRAFT_CORE_EXPORT QString cacheDir(Scope scope);   // downloaded packages
UPDRAFT_CORE_EXPORT QString logDir(Scope scope);
UPDRAFT_CORE_EXPORT QString databaseFile(Scope scope);
UPDRAFT_CORE_EXPORT QString ipcSocketName(Scope scope); // QLocalServer name / path
} // namespace paths

} // namespace updraft
