#pragma once
#include "updraft/fleet/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// What may come next at the end of a piece of rule text, from the schema and the grammar: field paths where a condition
// starts, the operators for a field's type after it, true/false or units where a value goes, and "and"/"or"/"rule" after a
// complete condition. Nothing is offered where free text goes (ids, titles, strings, numbers).
struct UPDRAFT_FLEET_EXPORT Completion
{
    std::vector<std::string> items; // already filtered by what has been typed of the current word
    int prefixLength = 0;           // UTF-16 units before the cursor that the chosen item replaces
};

class UPDRAFT_FLEET_EXPORT RuleCompletion
{
public:
    static Completion at(std::string_view textBeforeCursor); // UTF-8
    static Completion inCondition(
        std::string_view textBeforeCursor); // the same in one condition on its own (RuleLanguage::parseCondition)

private:
    static Completion complete(std::string_view before, bool conditionOnly);
};

} // namespace updraft::fleet
