// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptTemplate.h                                                                    |
// | Description: Short scripts to start from: each is complete, harmless and prints something.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/script_text/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// Short scripts to start from: each is complete, harmless and prints something.
struct UPDRAFT_SCRIPT_TEXT_EXPORT ScriptTemplate
{
    std::string interpreter;
    std::string name;
    std::string body;
    static const std::vector<ScriptTemplate>& all();
    static std::vector<ScriptTemplate> of(std::string_view interpreter);

    static ScriptTemplate make(const char* interpreter, const char* name, const char* body);
    static std::vector<ScriptTemplate> table();
};

} // namespace updraft::fleet
