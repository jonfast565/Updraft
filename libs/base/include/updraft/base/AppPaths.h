// +--------------------------------------------------------------------------------------------------+
// | File:        AppPaths.h                                                                          |
// | Description: Where Updraft keeps its files.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <string>

namespace updraft::base
{

// Where Updraft keeps its files. System scope: the daemon running as root/SYSTEM managing machine-wide installs.
// User scope: a per-user daemon or the tray app with an embedded agent. Paths are UTF-8 with '/' separators.
// User-scope locations follow the platform conventions QStandardPaths used (macOS: ~/Library/...; Linux: XDG, with
// /run/user/<uid> or the data directory when XDG_RUNTIME_DIR is unset; Windows: %LOCALAPPDATA%). Only macOS is
// /verified.
class UPDRAFT_BASE_EXPORT AppPaths
{
public:
    enum class Scope
    {
        System,
        User
    };

    static std::string stateDir(Scope scope); // database, journal backups
    static std::string cacheDir(Scope scope); // downloaded packages
    static std::string logDir(Scope scope);
    static std::string configFile(Scope scope); // the agent's settings, where the installers put them too
    static std::string databaseFile(Scope scope);
    static std::string ipcSocketName(Scope scope); // local socket name / path

    // The platform's per-user data and cache directories (without the app name).
    static std::string userDataHome();
    static std::string userCacheHome();

private:
    static std::string slashes(std::string p);
    static std::string systemBase();
    static std::string userBase();
};

} // namespace updraft::base
