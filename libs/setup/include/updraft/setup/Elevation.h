// +--------------------------------------------------------------------------------------------------+
// | File:        Elevation.h                                                                         |
// | Description: Running the installer with administrator rights.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/Export.h"

#include <string>
#include <vector>

namespace updraft::setup
{

// Running the installer with administrator rights.
class UPDRAFT_SETUP_EXPORT Elevation
{
public:
    static bool isElevated();
    // Re-runs this executable with `args` (already childArguments()) through the platform's elevation prompt
    // (base::Elevated; on Windows in UPDRAFT_WINDOWS_SUPPORT builds). On success the elevated process has already
    // finished; *exitCode is its exit status.
    static bool relaunch(const std::vector<std::string>& args, int* exitCode, std::string* err);
    // The arguments the elevated child gets: --elevated (and --sha256 of the package the parent checked) go first,
    // because /D= takes everything after it.
    static std::vector<std::string> childArguments(const std::vector<std::string>& args,
                                                   const std::string& packageSha256);
};

} // namespace updraft::setup
