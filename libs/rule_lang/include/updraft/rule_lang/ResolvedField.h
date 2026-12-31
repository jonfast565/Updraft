// +--------------------------------------------------------------------------------------------------+
// | File:        ResolvedField.h                                                                     |
// | Description: A path such as "disk.free" resolved to its definition and the fact key it reads.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Export.h"
#include "updraft/rule_lang/FieldDef.h"
#include "updraft/rule_lang/ObjectDef.h"

#include <string>

namespace updraft::fleet
{

// A path such as "disk.free" resolved to its definition and the fact key it reads.
struct UPDRAFT_RULE_LANG_EXPORT ResolvedField
{
    const ObjectDef* object = nullptr;
    const FieldDef* field = nullptr;
    std::string factKey;
    std::string objectKey; // the product name for keyed objects
};

} // namespace updraft::fleet
