// +--------------------------------------------------------------------------------------------------+
// | File:        FieldDef.h                                                                          |
// | Description: One field of an object in compliance rules: its type, the fact behind it and its    |
// |              unit.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/FieldType.h"

#include <string>
#include <vector>

namespace updraft::fleet
{

struct UPDRAFT_FLEET_EXPORT FieldDef
{
    std::string name; // "free"
    FieldType type;
    std::string factKey;  // the fact the agent reports: "disk.free_gb"; "%1" stands for the object's key (product name)
    std::string baseUnit; // for Size/Duration: the unit the fact is reported in ("GB", "min")
    std::string description;
    bool mayBeUnknown = false; // the agent says "unknown" when it could not find out; no rule on the field passes then
    std::vector<std::string> choices = {}; // for Choice: the answers there are, "unknown" not among them
};

} // namespace updraft::fleet
