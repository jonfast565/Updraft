// +--------------------------------------------------------------------------------------------------+
// | File:        RequirementStatus.h                                                                 |
// | Description: One `Requires` line as this machine meets it (Interpreter::checkRequirements).      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <string>

namespace updraft::uds
{

// One `Requires` line as this machine meets it (Interpreter::checkRequirements).
struct RequirementStatus
{
    std::string kind; // os | desktop | diskspace | memory | runtime | command | check
    std::string what; // "Windows 10.0.19041 or later", "500 MB free on C:\\...", "vcredist-x64 14.38"
    bool met = false;
    bool willInstall = false; // unmet, but the package carries an installer for it (run before the first op)
    std::string found;        // what is there now ("13.0", "120 MB free", "not found")
    std::string message;      // for the user when unmet
    std::string section;      // the part it is for (/section); empty: the whole package
};

} // namespace updraft::uds
