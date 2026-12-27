// +--------------------------------------------------------------------------------------------------+
// | File:        ServerUnit.h                                                                        |
// | Description: What the two are given, and where it lies.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_setup/Export.h"
#include "updraft/fleet_setup/ServerService.h"

#include <string>

namespace updraft::fleet_setup
{

// What the two are given, and where it lies.
class UPDRAFT_FLEET_SETUP_EXPORT ServerUnit
{
public:
    static constexpr const char* kLaunchd = "com.updraft.fleet-server";
    static constexpr const char* kSystemd = "updraft-fleet-server.service";
    static std::string launchd(const ServerService::Spec& s); // "" when a path can't go in
    static std::string systemd(const ServerService::Spec& s); // the same
};

} // namespace updraft::fleet_setup
