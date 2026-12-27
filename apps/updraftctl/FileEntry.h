// +--------------------------------------------------------------------------------------------------+
// | File:        FileEntry.h                                                                         |
// | Description: One file or folder to go into a Linux package, with its path, mode and contents.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::nativepkg
{

struct FileEntry
{
    std::string path; // absolute, e.g. /usr/lib/updraft/setup/acme/setup.upkg
    int mode = 0644;
    std::string data;
    bool dir = false;
};

} // namespace updraft::nativepkg
