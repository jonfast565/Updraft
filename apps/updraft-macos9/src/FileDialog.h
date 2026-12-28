// +--------------------------------------------------------------------------------------------------+
// | File:        FileDialog.h                                                                        |
// | Description: Lets a person choose a file.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Files.h>
#include <string>

namespace updraft::macos9
{

// Lets a person choose a file. It is the older dialog, which every system here has.
class FileDialog
{
public:
    static bool pick(OSType type, std::string* path); // type 0: any
};

} // namespace updraft::macos9
