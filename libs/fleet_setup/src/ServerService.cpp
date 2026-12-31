#include "updraft/fleet_setup/ServerService.h"

#include "LaunchdSession.h"
#include "NoSession.h"
#include "SystemdSession.h"
#include "updraft/base/Platform.h"

namespace updraft::fleet_setup
{

std::unique_ptr<ServerService> ServerService::system()
{
    switch (base::Platform::currentOs())
    {
    case base::Os::MacOS:
        return std::make_unique<LaunchdSession>();
    case base::Os::Linux:
        return std::make_unique<SystemdSession>();
    case base::Os::Windows:
        return std::make_unique<NoSession>("On Windows the fleet server has an installer of its own.");
    default:
        return std::make_unique<NoSession>("The fleet server can't be set up on this system from here.");
    }
}

} // namespace updraft::fleet_setup
