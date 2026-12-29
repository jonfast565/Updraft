// +--------------------------------------------------------------------------------------------------+
// | File:        PifFile.h                                                                           |
// | Description: What tells Windows 3.1 how to run a DOS program: without one, a program that isn't  |
// |              in front stands still.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

#include <string>

namespace updraft::win9x
{

// What tells Windows 3.1 how to run a DOS program: without one, a program that isn't in front stands still.
class PifFile
{
public:
    // Empty when something is longer than it may be.
    static std::string text(const std::string& program, const std::string& arguments, const std::string& folder);
};

} // namespace updraft::win9x
