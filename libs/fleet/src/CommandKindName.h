// +--------------------------------------------------------------------------------------------------+
// | File:        CommandKindName.h                                                                   |
// | Description: The word under which a kind of script check is written.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/ScriptCheck.h"

#include <cctype>

namespace updraft::fleet
{

struct CommandKindName
{
    ScriptCheck::Kind k;
    const char* name;
};

} // namespace updraft::fleet
