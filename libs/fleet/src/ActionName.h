// +--------------------------------------------------------------------------------------------------+
// | File:        ActionName.h                                                                        |
// | Description: The word under which a command's action is written.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/CommandAction.h"

#include <cctype>

namespace updraft::fleet
{

struct ActionName
{
    CommandAction a;
    const char* name;
};

} // namespace updraft::fleet
