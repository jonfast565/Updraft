// +--------------------------------------------------------------------------------------------------+
// | File:        ResolvedField.h                                                                     |
// | Description: A path such as "disk.free" resolved to its definition and the fact key it reads.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/FieldDef.h"
#include "updraft/fleet/ObjectDef.h"

#include <string>

namespace updraft::fleet
{

// A path such as "disk.free" resolved to its definition and the fact key it reads.
struct UPDRAFT_FLEET_EXPORT ResolvedField
{
    const ObjectDef* object = nullptr;
    const FieldDef* field = nullptr;
    std::string factKey;
    std::string objectKey; // the product name for keyed objects
};

} // namespace updraft::fleet
