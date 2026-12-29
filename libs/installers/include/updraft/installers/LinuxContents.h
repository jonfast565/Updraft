// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxContents.h                                                                     |
// | Description: What goes into a .deb or an .rpm.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/PackedFile.h"

#include <string>
#include <vector>

namespace updraft::installers
{

// What goes into a .deb or an .rpm.
struct LinuxContents
{
    std::string name; // as LinuxNames::package has it
    std::string version;
    std::string arch; // "amd64" or "arm64" for a .deb, "x86_64" or "aarch64" for an .rpm
    std::string summary;
    std::string maintainer;
    std::vector<PackedFile> files; // whole paths; of the folders only those that belong to the package
    std::string afterInstall;      // shell commands without the first line; "" = no script
    std::string beforeRemove;      // run when it is removed, not when a newer one replaces it
    bool compressed = true;        // off for files that are packed already
};

} // namespace updraft::installers
