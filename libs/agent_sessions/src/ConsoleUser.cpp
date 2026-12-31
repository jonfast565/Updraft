#include "updraft/agent_sessions/ConsoleUser.h"

#include "system/ScreenSession.h"

namespace updraft::agent
{

bool ConsoleUser::is(const ipc::Peer& peer)
{
    return ScreenSession::here().holds(peer);
}

bool ConsoleUser::nobody()
{
    return ScreenSession::here().nobody();
}

} // namespace updraft::agent
