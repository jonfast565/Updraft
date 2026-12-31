// +--------------------------------------------------------------------------------------------------+
// | File:        ExampleFiles.h                                                                      |
// | Description: Writes the files of an example into a folder, none of them over one that is already |
// |              there.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

#include <string>
#include <utility>
#include <vector>

// Writes the files of an example into a folder, none of them over one that is already there.
class ExampleFiles
{
public:
    static int write(const std::string& dir,
                     const std::vector<std::pair<std::string, std::string>>& files); // the exit code
};
