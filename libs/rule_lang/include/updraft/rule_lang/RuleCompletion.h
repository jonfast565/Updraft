// +--------------------------------------------------------------------------------------------------+
// | File:        RuleCompletion.h                                                                    |
// | Description: What could be typed next at a place in compliance rules or in a search condition.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Completion.h"
#include "updraft/rule_lang/Export.h"

#include <string_view>

namespace updraft::fleet
{

class UPDRAFT_RULE_LANG_EXPORT RuleCompletion
{
public:
    static Completion at(std::string_view textBeforeCursor); // UTF-8
    static Completion inCondition(
        std::string_view textBeforeCursor); // the same in one condition on its own (RuleLanguage::parseCondition)

private:
    static bool wordUnit(char16_t c);
    static bool startsWithIgnoringCase(std::string_view s, std::string_view prefix);

    static Completion complete(std::string_view before, bool conditionOnly);
};

} // namespace updraft::fleet
