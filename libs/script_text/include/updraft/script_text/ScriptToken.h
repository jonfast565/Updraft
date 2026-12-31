// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptToken.h                                                                       |
// | Description: The kinds of pieces a script is split into for highlighting.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/script_text/Export.h"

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
