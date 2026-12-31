// +--------------------------------------------------------------------------------------------------+
// | File:        RuleToken.h                                                                         |
// | Description: What a piece of a rule's text is, such as a keyword, a field or a unit, for         |
// |              highlighting.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"

namespace updraft::fleet_ui
{

enum class RuleToken
{
    Plain,
    Keyword,
    Object,
    Name,
    Field,
    Operator,
    Number,
    Unit,
    String,
    Version,
    Comment,
    Punct
};

} // namespace updraft::fleet_ui
