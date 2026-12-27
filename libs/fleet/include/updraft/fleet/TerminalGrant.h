// +--------------------------------------------------------------------------------------------------+
// | File:        TerminalGrant.h                                                                     |
// | Description: A shell on the machine, as the agent's own account.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/SessionGrant.h"

#include <string>

namespace updraft::fleet
{

// A shell on the machine, as the agent's own account. A grant of its own: who may see a screen may not have this too.
struct UPDRAFT_FLEET_EXPORT TerminalGrant : SessionGrant
{
    static bool read(const base::Json& o, TerminalGrant* out, std::string* why);

    static base::Json toJson(const TerminalGrant& g) { return commonJson(g); }
};

} // namespace updraft::fleet
