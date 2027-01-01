#include "updraft/agent_config/DesktopConfig.h"

#include "updraft/fleet/DesktopGrant.h"

namespace updraft::agent
{

std::string DesktopConfig::problem() const
{
    if (maxMinutes < 1 || maxMinutes > fleet::DesktopGrant::kMaxMinutes)
    {
        return "desktop.max_minutes must be 1 or more";
    }

    return maxFps < 1 || maxFps > 60 ? "desktop.max_fps must be 1 to 60" : "";
}

} // namespace updraft::agent
