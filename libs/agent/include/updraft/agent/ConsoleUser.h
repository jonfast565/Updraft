// +--------------------------------------------------------------------------------------------------+
// | File:        ConsoleUser.h                                                                       |
// | Description: The user at this machine's own screen, from the operating system.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/ipc/Peer.h"

namespace updraft::agent
{

// The user at this machine's own screen, from the operating system.
class UPDRAFT_AGENT_EXPORT ConsoleUser
{
public:
    static bool is(const ipc::Peer& peer); // false when it cannot be told
    static bool nobody();                  // nobody is logged in there, for sure
};

} // namespace updraft::agent
