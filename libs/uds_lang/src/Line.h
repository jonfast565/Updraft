// +--------------------------------------------------------------------------------------------------+
// | File:        Line.h                                                                              |
// | Description: A line of script text with the file, line and column it came from.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdlib>
#include <string>

namespace updraft::uds
{

struct Line
{
    std::string text;
    int file = 0;
    int line = 0;
    int colOffset = 0;
};

} // namespace updraft::uds
