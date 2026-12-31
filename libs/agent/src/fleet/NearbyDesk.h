// +--------------------------------------------------------------------------------------------------+
// | File:        NearbyDesk.h                                                                        |
// | Description: Packages from and for the machines nearby whose certificates count.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/NearbyServer.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/io/Scheduler.h"

#include <memory>
#include <string>

namespace updraft::agent
{

class FleetLink;
class InstallDesk;
class TrustKeeper;
class Voice;

// Packages from and for the machines nearby whose certificates count.
class NearbyDesk
{
public:
    NearbyDesk(const AgentConfig& config, Voice& voice, io::Scheduler& scheduler, TrustKeeper& trust, FleetLink& link,
               const std::unique_ptr<InstallDesk>& installs)
        : m_config(config),
          m_voice(voice),
          m_scheduler(scheduler),
          m_trust(trust),
          m_link(link),
          m_installs(installs)
    {}

    void begin();
    void share(); // the trust file in force says who may have them
    void offer(const std::string& sha256, const std::string& path);

    void end() { m_nearbyServer.reset(); }

    const NearbyServer* server() const { return m_nearbyServer.get(); } // while the owner shares the cache

private:
    const AgentConfig& m_config;
    Voice& m_voice;
    io::Scheduler& m_scheduler;
    TrustKeeper& m_trust;
    FleetLink& m_link;
    const std::unique_ptr<InstallDesk>& m_installs;
    std::unique_ptr<NearbyServer> m_nearbyServer;
};

} // namespace updraft::agent
