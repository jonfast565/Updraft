// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxPackage.h                                                                      |
// | Description: What a package around the setup program holds, and its scripts (public so that the  |
// |              tests can check them).                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Spec.h"
#include "updraft/installers/LinuxContents.h"

#include <string>
#include <vector>

namespace updraft::nativepkg
{

// What a package around the setup program holds, and its scripts (public so that the tests can check them).
class LinuxPackage
{
public:
    // The command line that installs silently with the given answers; the same for pkg, deb and rpm.
    //   sets: NAME=VALUE ; sections: comma list or empty
    static std::vector<std::string> silentSetupArguments(const std::vector<std::string>& sets,
                                                         const std::string& sections);
    static std::string setupDirFor(const std::string& product); // /usr/lib/updraft/setup/<product>
    static std::string postInstallBody(const Spec& s);          // shell commands (no shebang)
    static std::string preRemoveBody(const Spec& s);            // shell commands, run only when the product is removed

    static installers::LinuxContents contents(const Spec& s); // for installers::DebWriter and RpmWriter

private:
    static std::vector<installers::PackedFile> payloadFiles(const Spec& s);
    static std::string scriptPreamble(const Spec& s);
};

} // namespace updraft::nativepkg
