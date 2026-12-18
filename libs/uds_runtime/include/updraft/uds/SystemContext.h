#pragma once
#include "updraft/uds_runtime/Export.h"
#include <QString>

namespace updraft::uds {

// Every system location the interpreter touches (built-in path variables and the env-var
// backends) comes from here, so tests can point all of it at a temporary root.
struct UPDRAFT_UDS_RUNTIME_EXPORT SystemContext {
    QString home;
    QString temp;
    QString programFiles;
    QString programFiles64;
    QString appData;
    QString localAppData;
    QString desktop;
    QString startMenuPrograms;        // this user's Start Menu / Applications / application menu
    QString commonStartMenuPrograms;  // all users' ($SMPROGRAMS when the script runs as admin)
    QString appDirAdmin;              // $APPDIR when the script runs as admin: Program Files / /Applications / /opt
    QString appDirUser;               // $APPDIR otherwise: %LOCALAPPDATA%\Programs / ~/Applications / ~/.local/opt
    QString programData;              // machine-wide application data (%ProgramData% on Windows)
    QString sysRoot;     // prefix for /etc/... style locations ("" = the real root)

    static SystemContext host();                        // the real machine
    static SystemContext sandbox(const QString &root);  // everything below `root`
};

} // namespace updraft::uds
