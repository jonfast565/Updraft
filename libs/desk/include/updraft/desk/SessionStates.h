// +--------------------------------------------------------------------------------------------------+
// | File:        SessionStates.h                                                                     |
// | Description: The names under which the states of a screen's session are written.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"
#include "updraft/desk/SessionState.h"

#include <string>

namespace updraft::desk
{

struct UPDRAFT_DESK_EXPORT SessionStates
{
    static std::string name(SessionState s);
};

} // namespace updraft::desk
