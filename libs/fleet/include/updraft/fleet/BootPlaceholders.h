// +--------------------------------------------------------------------------------------------------+
// | File:        BootPlaceholders.h                                                                  |
// | Description: The {{words}} of an answer file that the boot server fills in for each machine.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/BootProfile.h"
#include "updraft/fleet/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// The {{words}} of an answer file that the boot server fills in for each machine. BootFiles has the value of each.
class UPDRAFT_FLEET_EXPORT BootPlaceholders
{
public:
    struct Placeholder
    {
        std::string name;
        std::string about;
    }; // the name without its braces

    static std::vector<Placeholder> of(BootProfile::Kind kind);
    static std::vector<std::string> unknown(BootProfile::Kind kind,
                                            std::string_view config);       // those nothing fills in, each once
    static bool callsBack(BootProfile::Kind kind, std::string_view config); // the installer can say that it is done
};

} // namespace updraft::fleet
