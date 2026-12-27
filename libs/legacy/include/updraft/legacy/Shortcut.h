// +--------------------------------------------------------------------------------------------------+
// | File:        Shortcut.h                                                                          |
// | Description: A shortcut an install script asks for: where it goes, what it starts and with which |
// |              arguments.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

struct UPDRAFT_LEGACY_EXPORT Shortcut
{
    std::string path;
    std::string target;
    std::string arguments;
    std::string icon;
    std::string description;
    std::string folder;
    std::vector<std::string> words; // the arguments, one by one
};

} // namespace updraft::legacy
