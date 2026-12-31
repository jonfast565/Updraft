// +--------------------------------------------------------------------------------------------------+
// | File:        PackageRef.h                                                                        |
// | Description: A system package by name, with a version or the newest there is.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Export.h"

#include <string>

namespace updraft::fleet
{

struct UPDRAFT_RULE_LANG_EXPORT PackageRef
{
    std::string name;
    std::string version; // "" = the newest the machine's repositories have
};

} // namespace updraft::fleet
