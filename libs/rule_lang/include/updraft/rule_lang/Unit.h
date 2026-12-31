// +--------------------------------------------------------------------------------------------------+
// | File:        Unit.h                                                                              |
// | Description: A unit of size or time in compliance rules and how many base units it is.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Export.h"

#include <string>

namespace updraft::fleet
{

struct UPDRAFT_RULE_LANG_EXPORT Unit
{
    std::string name; // "GB", "m"
    double factor;    // how many of the field's base unit one of these is
};

} // namespace updraft::fleet
