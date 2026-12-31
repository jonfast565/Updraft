// +--------------------------------------------------------------------------------------------------+
// | File:        MacroCommand.h                                                                      |
// | Description: updraftctl fleet macro check FILE: reads a macro as an agent would, without sending |
// |              it anywhere.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

#include <string>
#include <vector>

// updraftctl fleet macro check FILE: reads a macro as an agent would, without sending it anywhere.
class MacroCommand
{
public:
    static int run(const std::vector<std::string>& args);
};
