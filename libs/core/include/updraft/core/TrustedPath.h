#pragma once
#include "updraft/core/Export.h"

#include <QString>

namespace updraft {

// Files and directories that a privileged agent reads configuration from, keeps state in, or executes from must be
// controlled by that agent alone. A path is trusted when it exists, is not a symbolic link, is owned by this process's
// user or by root, and cannot be written by anyone else (POSIX: no group/other write bit; Windows: owner is this user,
// SYSTEM or Administrators, and Everyone / Authenticated Users / Users have no write, delete or ownership rights).
// The Windows branch is untested.
UPDRAFT_CORE_EXPORT bool isTrustedPath(const QString &path, QString *why);
// Only the first half: exists, is not a link, and is owned by this user or root (Windows: this user, SYSTEM or
// Administrators). Such a path may be too open, but nobody else can change who owns it.
UPDRAFT_CORE_EXPORT bool isOwnedByUs(const QString &path);

// Creates `dir` (and missing parents) if needed and restricts it to its owner: POSIX mode `posixMode` (e.g. 0700);
// Windows: a protected DACL granting SYSTEM, Administrators and the current user full control (untested).
// An existing directory is restricted the same way, then checked with isTrustedPath().
UPDRAFT_CORE_EXPORT bool makePrivateDir(const QString &dir, int posixMode, QString *why);

} // namespace updraft
