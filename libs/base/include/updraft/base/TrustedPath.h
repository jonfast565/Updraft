// +--------------------------------------------------------------------------------------------------+
// | File:        TrustedPath.h                                                                       |
// | Description: Files and directories that a privileged agent reads configuration from, keeps state |
// |              in, or executes from must be controlled by that agent alone.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <string>

namespace updraft::base
{

// Files and directories that a privileged agent reads configuration from, keeps state in, or executes from must be
// controlled by that agent alone. A path is trusted when it exists, is not a symbolic link, is owned by this process's
// user or by root, and cannot be written by anyone else (POSIX: no group/other write bit; Windows: owner is this user,
// SYSTEM or Administrators, and Everyone / Authenticated Users / Users have no write, delete or ownership rights).
// Paths are UTF-8.
class UPDRAFT_BASE_EXPORT TrustedPath
{
public:
    static bool isTrusted(const std::string& path, std::string* why);
    // Only the first half: exists, is not a link, and is owned by this user or root (Windows: this user, SYSTEM or
    // Administrators). Such a path may be too open, but nobody else can change who owns it.
    static bool isOwnedByUs(const std::string& path);
    // Creates `dir` (and missing parents) if needed and restricts it to its owner: POSIX mode `posixMode` (e.g. 0700);
    // Windows: a protected DACL granting SYSTEM, Administrators and the current user full control.
    // An existing directory is restricted the same way, then checked with isTrusted().
    static bool makePrivateDir(const std::string& dir, int posixMode, std::string* why);
    // Restricts an existing file or folder to its owner: POSIX 0600 (a folder 0700); Windows: the protected DACL above.
    static bool restrictToOwner(const std::string& path, std::string* why);
    // Everyone may read it, only SYSTEM, Administrators and root may write: POSIX 0755 (a file 0644); Windows: a
    // protected DACL that what is made in the folder inherits, owned by Administrators. For an administrator's process.
    static bool shareReadOnly(const std::string& path, std::string* why);
    // Whether only its owner may use it: POSIX no group or other bits; Windows a protected DACL that grants nobody but
    // SYSTEM, Administrators and the current user.
    static bool isPrivate(const std::string& path);
    // Whether a program there is safe to start as the administrator: links followed, neither it nor a folder above it
    // can be changed by anybody else. Only for POSIX; on Windows always true.
    static bool onlyAdministratorsChange(const std::string& path);

private:
    static bool fail(std::string* why, std::string m);
    static bool createDirs(const std::string& dir);
};

} // namespace updraft::base
