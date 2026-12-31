// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsEndpoint.h                                                                  |
// | Description: The local socket the window reads this agent's settings from: for whoever sits at   |
// |              the screen, whatever else the owner switched off, since it is where they would      |
// |              switch it on again.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/ipc/Server.h"
#include "updraft/model/SystemReport.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// The local socket the window reads this agent's settings from: for whoever sits at the screen, whatever else the owner
// switched off, since it is where they would switch it on again. It never changes anything (OwnFile does, with an
// administrator's rights), and tells no secret.
class UPDRAFT_AGENT_EXPORT SettingsEndpoint
{
public:
    struct Now
    {
        bool waiting = false;        // new settings are there, but the agent is still busy
        SystemReport::States system; // how those of the operating system stand
    };

    using Ask = std::function<Now()>;
    SettingsEndpoint(io::Reactor& reactor, const AgentConfig& config, Ask ask);
    bool listen(const std::string& agentName, std::string* err);
    void announce(); // the file is another one now

    void setPeerLookup(ipc::Server::PeerLookup f) { m_server.setPeerLookup(std::move(f)); } // tests

    // settings, and settingsCheck {"edit"}: {"problem": ""}, whether that edit would be taken
    static ipc::Reply handle(const AgentConfig& config, const Now& now, const std::string& method,
                             const base::Json& params);

private:
    static base::Json view(const AgentConfig& config, const Now& now);
    const AgentConfig& m_config;
    ipc::Server m_server;
};

} // namespace updraft::agent
