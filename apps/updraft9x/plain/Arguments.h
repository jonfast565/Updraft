// +--------------------------------------------------------------------------------------------------+
// | File:        Arguments.h                                                                         |
// | Description: What the setup program and the uninstaller are told: /S asks nothing, /D=FOLDER     |
// |              comes last and takes the rest of the line, as people know it from others.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::plain_setup
{

// What the setup program and the uninstaller are told: /S asks nothing, /D=FOLDER comes last and takes the rest of the
// line, as people know it from others.
struct Arguments
{
    bool silent = false;
    std::string folder; // "" = the usual one
    std::string from;   // the copy of an uninstaller on Windows 95: the folder to remove
    bool wrong = false;

    static Arguments read(std::string line); // without the program's name
    static Arguments ofProgram();
};

} // namespace updraft::plain_setup
