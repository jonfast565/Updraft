// +--------------------------------------------------------------------------------------------------+
// | File:        DesktopGrant.h                                                                      |
// | Description: To see a machine's screen, or also to control it.                                   |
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

// To see a machine's screen, or also to control it.
struct UPDRAFT_FLEET_EXPORT DesktopGrant : SessionGrant
{
    enum class Scope
    {
        View,
        Control
    };
    Scope scope = Scope::View;

    static bool read(const base::Json& o, DesktopGrant* out, std::string* why);
    static base::Json toJson(const DesktopGrant& g);

    static std::string scopeName(Scope s) { return s == Scope::Control ? "control" : "view"; }
};

} // namespace updraft::fleet
