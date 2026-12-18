#pragma once
#include "updraft/core/Export.h"

#include <QFileDevice>

namespace updraft {

// POSIX octal mode <-> Qt permission flags (owner/group/other only; Qt's duplicate "User" flags are ignored).
UPDRAFT_CORE_EXPORT QFileDevice::Permissions permissionsFromMode(int mode);
UPDRAFT_CORE_EXPORT int modeFromPermissions(QFileDevice::Permissions p);
// Normalised package/installed mode: 0755 if any exec bit is set (or for directories), else 0644.
UPDRAFT_CORE_EXPORT int normalizedMode(int mode, bool isDir);

} // namespace updraft
