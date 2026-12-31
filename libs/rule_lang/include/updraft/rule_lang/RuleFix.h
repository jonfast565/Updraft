// +--------------------------------------------------------------------------------------------------+
// | File:        RuleFix.h                                                                           |
// | Description: What somebody wrote to put right what a rule finds wrong: a script, or an operation |
// |              on packages.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Export.h"
#include "updraft/rule_lang/Packages.h"

#include <optional>
#include <string>

namespace updraft::fleet
{

// What somebody wrote to put right what a rule finds wrong: a script, or an operation on packages. It is a suggestion:
// it runs only when a person signs it, as any other command, and the server that keeps it can't.
struct RuleFix
{
    static constexpr std::size_t kMaxBody = 16 * 1024;
    std::string interpreter; // one of ScriptLanguages
    std::string script;
    std::optional<Packages> packages = std::nullopt; // set: this instead of a script
};

} // namespace updraft::fleet
