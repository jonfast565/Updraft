// +--------------------------------------------------------------------------------------------------+
// | File:        PortalEndpoint.h                                                                    |
// | Description: The local socket "Get software" works through, for whoever sits at this machine: a  |
// |              machine-wide agent's main socket is closed to ordinary users.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/ipc/Server.h"

#include <string>

namespace updraft::agent
{

class AgentEngine;

// The local socket "Get software" works through, for whoever sits at this machine: a machine-wide agent's main socket
// is closed to ordinary users. It names packages of the catalogue and nothing else; versions, sources and what is
// allowed come from what was signed.
//   methods: portal {offset}, portalPackage {id}, portalIcon {icon}, portalInstall {id}, portalRemove {id},
//   portalRequest {id, note}, checkNow and what SelfService answers
//   events : portalChanged, portalProgress {id, phase, progress, remaining}, portalIcon {icon, ok}, portalChecking {on}
class UPDRAFT_AGENT_EXPORT PortalEndpoint
{
public:
    PortalEndpoint(io::Reactor& reactor, AgentEngine& engine);
    bool listen(const std::string& agentName, std::string* err);
    void engineEvent(const std::string& name,
                     const base::Json& params); // every event of the engine; passes on what belongs here

    void setPeerLookup(ipc::Server::PeerLookup f) { m_server.setPeerLookup(std::move(f)); } // tests

    static ipc::Reply handle(AgentEngine& engine, const std::string& method, const base::Json& params,
                             const ipc::Peer& peer);

private:
    AgentEngine& m_engine;
    ipc::Server m_server;
};

} // namespace updraft::agent
