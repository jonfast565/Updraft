// +--------------------------------------------------------------------------------------------------+
// | File:        RestartEndpoint.h                                                                   |
// | Description: The local socket a person's tray app sees a planned restart on and puts it off      |
// |              with.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/Scope.h"
#include "updraft/base/Time.h"
#include "updraft/ipc/Server.h"

#include <functional>
#include <string>

namespace updraft::agent
{

class RestartKeeper;

// The local socket a person's tray app sees a planned restart on and puts it off with. The agent's main socket is not
// for them (a machine-wide agent's is closed to ordinary users); this one exists only while the owner's restart setting
// is on, carries nothing else, and serves the user at the screen.
class UPDRAFT_AGENT_EXPORT RestartEndpoint
{
public:
    RestartEndpoint(io::Reactor& reactor, RestartKeeper& keeper, std::function<base::TimePoint()> now, Scope scope);
    bool listen(const std::string& agentName, std::string* err);
    void announce();

    void setPeerLookup(ipc::Server::PeerLookup f) { m_server.setPeerLookup(std::move(f)); } // tests

    // restartStatus, and postponeRestart {"minutes": N} (from now, at most the owner's limit)
    static ipc::Reply handle(RestartKeeper& keeper, base::TimePoint now, const std::string& method,
                             const base::Json& params);

private:
    Scope m_scope;
    RestartKeeper& m_keeper;
    ipc::Server m_server;
};

} // namespace updraft::agent
