#include "updraft/fleet_setup/ServerService.h"

#include "OwnSession.h"
#include "updraft/base/Plist.h"
#include "updraft/base/Text.h"

#include <cstdlib>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::fleet_setup
{

std::unique_ptr<ServerService> ServerService::system()
{
    return std::make_unique<OwnSession>();
}

} // namespace updraft::fleet_setup
