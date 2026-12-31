// +--------------------------------------------------------------------------------------------------+
// | File:        Mode.h                                                                              |
// | Description: How one interpreter is told to parse a script without running it.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

namespace updraft::fleet
{

struct Mode
{
    std::vector<std::string> before; // the arguments before the file
    const char* helper = nullptr;    // a script of our own that parses the file, run in its place
};

} // namespace updraft::fleet
