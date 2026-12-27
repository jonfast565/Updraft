// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptToken.h                                                                       |
// | Description: The kinds of pieces a script is split into for highlighting.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

namespace updraft::fleet
{

enum class ScriptToken
{
    Plain,
    Keyword,
    Builtin,
    Variable,
    String,
    Number,
    Comment,
    Operator,
    Name
};

} // namespace updraft::fleet
