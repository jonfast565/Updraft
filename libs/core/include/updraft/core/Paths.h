#pragma once
// QString spellings of base::AppPaths for code that still speaks Qt.
#include "updraft/base/AppPaths.h"

#include <QString>

namespace updraft {

using Scope = base::AppPaths::Scope;

namespace paths {
inline QString stateDir(Scope s) { return QString::fromStdString(base::AppPaths::stateDir(s)); }
inline QString cacheDir(Scope s) { return QString::fromStdString(base::AppPaths::cacheDir(s)); }
inline QString logDir(Scope s) { return QString::fromStdString(base::AppPaths::logDir(s)); }
inline QString databaseFile(Scope s) { return QString::fromStdString(base::AppPaths::databaseFile(s)); }
inline QString ipcSocketName(Scope s) { return QString::fromStdString(base::AppPaths::ipcSocketName(s)); }
} // namespace paths

} // namespace updraft
