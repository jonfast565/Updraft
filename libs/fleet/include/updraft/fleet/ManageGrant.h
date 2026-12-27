// +--------------------------------------------------------------------------------------------------+
// | File:        ManageGrant.h                                                                       |
// | Description: The machine's services, processes and log: to look at them, or also to start, stop  |
// |              and end them.                                                                       |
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

// The machine's services, processes and log: to look at them, or also to start, stop and end them. No shell, no screen:
// a grant of its own too.
struct UPDRAFT_FLEET_EXPORT ManageGrant : SessionGrant
{
    bool control = false;

    static bool read(const base::Json& o, ManageGrant* out, std::string* why);

    static base::Json toJson(const ManageGrant& g) { return commonJson(g).set("scope", scopeName(g.control)); }

    static std::string scopeName(bool control) { return control ? "control" : "view"; }
};

} // namespace updraft::fleet
