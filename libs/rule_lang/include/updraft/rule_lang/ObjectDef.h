// +--------------------------------------------------------------------------------------------------+
// | File:        ObjectDef.h                                                                         |
// | Description: An object that compliance rules can ask about, with its fields.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Export.h"
#include "updraft/rule_lang/FieldDef.h"

#include <string>
#include <vector>

namespace updraft::fleet
{

struct UPDRAFT_RULE_LANG_EXPORT ObjectDef
{
    std::string name; // "disk"
    std::string description;
    bool keyed = false; // true: written object.<key>.field, e.g. product.acme-app.installed
    std::vector<FieldDef> fields;
};

} // namespace updraft::fleet
