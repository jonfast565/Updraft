#include "NearbyDesk.h"

#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/agent_install/InstallDesk.h"

#include "FleetLink.h"
#include "updraft/agent/NearbyPass.h"
#include "updraft/base/Time.h"
#include "updraft/model/DocumentKind.h"

#include <algorithm>

namespace updraft::agent
{

void NearbyDesk::begin()
{
    if (!m_config.nearby.from.empty())
    {
        const auto authorize = [this](const std::string& path)
        {
            const auto resources = [this](std::string_view text)
            {
                return m_link.identity().sign(DocumentKind::Nearby, text);
            };

            return NearbyPass::header(m_link.identity().certificate(), path, base::Time::now(), resources);
        };

        m_installs->askNearby(m_config.nearby.from, authorize);
    }

    if (!m_config.nearby.serve)
    {
        return;
    }

    const auto logNearby = [this](const std::string& level, const std::string& line)
    {
        m_voice.log(level, {}, line);
    };

    m_nearbyServer = std::make_unique<NearbyServer>(m_scheduler, m_config.nearby, logNearby);
    share();
    m_nearbyServer->start(m_installs->cache().files());
}

void NearbyDesk::share()
{
    if (m_nearbyServer && m_trust.trust().file())
    {
        m_nearbyServer->believe(*m_trust.trust().file());
    }
}

void NearbyDesk::offer(const std::string& sha256, const std::string& path)
{
    if (m_nearbyServer)
    {
        m_nearbyServer->offer(sha256, path);
    }
}

} // namespace updraft::agent
