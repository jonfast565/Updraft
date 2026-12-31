// +--------------------------------------------------------------------------------------------------+
// | File:        Completion.h                                                                        |
// | Description: What may come next at the end of a piece of rule text, from the schema and the      |
// |              grammar: field paths where a condition starts, the operators for a field's type     |
// |              after it, true/false or units where a value goes, and "and"/"or"/"rule" after a     |
// |              complete condition.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Export.h"

#include <string>
#include <vector>

namespace updraft::fleet
{

// What may come next at the end of a piece of rule text, from the schema and the grammar: field paths where a condition
// starts, the operators for a field's type after it, true/false or units where a value goes, and "and"/"or"/"rule"
// after a complete condition. Nothing is offered where free text goes (ids, titles, strings, numbers).
struct UPDRAFT_RULE_LANG_EXPORT Completion
{
    std::vector<std::string> items; // already filtered by what has been typed of the current word
    int prefixLength = 0;           // UTF-16 units before the cursor that the chosen item replaces
};

} // namespace updraft::fleet
