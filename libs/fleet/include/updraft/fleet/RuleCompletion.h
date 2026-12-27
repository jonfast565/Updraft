// +--------------------------------------------------------------------------------------------------+
// | File:        RuleCompletion.h                                                                    |
// | Description: What could be typed next at a place in compliance rules or in a search condition.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Completion.h"
#include "updraft/fleet/Export.h"

#include <string_view>

namespace updraft::fleet
{

class UPDRAFT_FLEET_EXPORT RuleCompletion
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
