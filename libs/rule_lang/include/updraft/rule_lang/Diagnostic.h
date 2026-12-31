// +--------------------------------------------------------------------------------------------------+
// | File:        Diagnostic.h                                                                        |
// | Description: An error in the text of compliance rules, with its place and a message.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Export.h"

#include <string>

namespace updraft::fleet
{

struct UPDRAFT_RULE_LANG_EXPORT Diagnostic
{
    // UTF-16 units into the text
    int offset = 0;
    int length = 0;
    // 1-based; column in UTF-16 units
    int line = 1;
    int column = 1;
    std::string message;
};

} // namespace updraft::fleet
