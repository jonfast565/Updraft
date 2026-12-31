// +--------------------------------------------------------------------------------------------------+
// | File:        ConsoleUser.h                                                                       |
// | Description: The user at this machine's own screen, from the operating system.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_sessions/Export.h"
#include "updraft/ipc/Peer.h"

namespace updraft::agent
{

// The user at this machine's own screen, from the operating system.
class UPDRAFT_AGENT_SESSIONS_EXPORT ConsoleUser
{
public:
    static bool is(const ipc::Peer& peer); // false when it cannot be told
    static bool nobody();                  // nobody is logged in there, for sure
};

} // namespace updraft::agent
