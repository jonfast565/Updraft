// +--------------------------------------------------------------------------------------------------+
// | File:        JoinByCode.h                                                                        |
// | Description: Joining with nothing but a code: finds the server that made it, and gets the        |
// |              fleet's root certificate there, as the agent's FleetByCode.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"

#include <string>

namespace updraft::legacy
{

// Joining with nothing but a code: finds the server that made it, and gets the fleet's root certificate there, as the
// agent's FleetByCode. What it found goes into the settings file, and the joining itself is as ever.
class UPDRAFT_LEGACY_EXPORT JoinByCode
{
public:
    // "" once the settings name the fleet, or why not. They stay as they are then.
    static std::string run(Host& host, const std::string& folder, const std::string& code);
    // For a settings file with a code and no fleet, as an installer or a person may leave one: does the rest.
    static std::string finish(Host& host, const std::string& folder);

private:
    struct Fleet
    {
        base::Json settings;
        std::string place; // discover::FoundPlace::dump()
        std::string trust; // Trust::toJson(): without it the place is worth nothing
    };

    static std::string find(Host& host, const base::Json& own, const std::string& code, Fleet* fleet);
    static std::string remember(Host& host, const std::string& folder, const Fleet& fleet);
};

} // namespace updraft::legacy
