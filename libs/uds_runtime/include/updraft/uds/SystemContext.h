// +--------------------------------------------------------------------------------------------------+
// | File:        SystemContext.h                                                                     |
// | Description: Every system location the interpreter touches (built-in path variables and the      |
// |              env-var backends) comes from here, so tests can point all of it at a temporary      |
// |              root.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <span>
#include <string>

namespace updraft::uds
{

// Every system location the interpreter touches (built-in path variables and the env-var
// backends) comes from here, so tests can point all of it at a temporary root. UTF-8, '/' separators.
struct UPDRAFT_UDS_RUNTIME_EXPORT SystemContext
{
    std::string home;
    std::string temp;
    std::string programFiles;
    std::string programFiles64;
    std::string appData;
    std::string localAppData;
    std::string desktop;
    std::string startMenuPrograms;       // this user's Start Menu / Applications / application menu
    std::string commonStartMenuPrograms; // all users' ($SMPROGRAMS when the script runs as admin)
    std::string appDirAdmin;             // $APPDIR when the script runs as admin: Program Files / /Applications / /opt
    std::string appDirUser;              // $APPDIR otherwise: %LOCALAPPDATA%\Programs / ~/Applications / ~/.local/opt
    std::string programData;             // machine-wide application data (%ProgramData% on Windows)
    std::string sysRoot;                 // prefix for /etc/... style locations ("" = the real root)

    static SystemContext host();                           // the real machine
    static SystemContext sandbox(const std::string& root); // everything below `root`

    // Every field with its name, so serialisers cannot miss one.
    struct Field
    {
        const char* name;
        std::string SystemContext::* member;
    };

    static std::span<const Field> fields();

    bool operator==(const SystemContext&) const = default;

private:
    static void placeFolders(SystemContext& context); // this system's, below its home
};

} // namespace updraft::uds
