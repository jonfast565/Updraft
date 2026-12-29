// +--------------------------------------------------------------------------------------------------+
// | File:        MsiWriter.h                                                                         |
// | Description: Writes an .msi for the whole computer with wixl, a program of msitools that has to  |
// |              be installed.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Export.h"
#include "updraft/installers/Job.h"
#include "updraft/installers/Layout.h"

#include <cstdint>
#include <string>

namespace updraft::installers
{

// Writes an .msi for the whole computer with wixl, a program of msitools that has to be installed. A newer version
// replaces an older one, and an older one is refused.
class UPDRAFT_INSTALLERS_EXPORT MsiWriter
{
public:
    static constexpr std::int64_t kLargest = 0x7fffffff;

    static std::string missing(); // "" or which program is not there, and how to get it
    static std::string versionProblem(const std::string& version); // Windows Installer counts to 255.255.65535
    static std::string write(const Layout& layout, const std::string& file, const Job& job = {}); // "" or why not
};

} // namespace updraft::installers
