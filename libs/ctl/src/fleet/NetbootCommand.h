// +--------------------------------------------------------------------------------------------------+
// | File:        NetbootCommand.h                                                                    |
// | Description: updraftctl fleet netboot example: a profiles file and its answer file to start      |
// |              from. netboot windows-files: WinPE's files out of an install ISO.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

#include <string>
#include <vector>

// updraftctl fleet netboot example: a profiles file and its answer file to start from. netboot windows-files: WinPE's
// files out of an install ISO.
class NetbootCommand
{
public:
    static int run(const std::vector<std::string>& args);
};
