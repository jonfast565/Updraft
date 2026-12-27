// +--------------------------------------------------------------------------------------------------+
// | File:        TypeRule.h                                                                          |
// | Description: How one type of installer is run by default: where it works, which program starts   |
// |              it and with what arguments.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/InstallerSpec.h"

namespace updraft::agent
{

struct TypeRule
{
    InstallerSpec::Type type;
    const char* onlyOn;            // "" = anywhere
    const char* program;           // "" = the installer file itself
    std::vector<std::string> args; // defaults; {file} and {root} are filled in
};

} // namespace updraft::agent
