// +--------------------------------------------------------------------------------------------------+
// | File:        Backend.h                                                                           |
// | Description: One system package manager: the program that shows it is installed, whether it      |
// |              needs root and takes versions.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/PackageManager.h"

namespace updraft::agent
{

struct Backend
{
    using Kind = PackageManager::Kind;

    Kind kind;
    // `tool` tells that it is installed
    const char* name;
    const char* tool;
    bool root;
    bool versions;
};

} // namespace updraft::agent
