// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptLexer.h                                                                       |
// | Description: Splits a script into coloured spans, one line at a time, from a table of rules per  |
// |              language.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/script_text/Export.h"
#include "updraft/script_text/ScriptLexState.h"
#include "updraft/script_text/ScriptSpan.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// Splits a script into coloured spans, one line at a time, from a table of rules per language. Each line is read once
// from left to right, without regular expressions, so the time grows with its length whatever the text is. It only
// colours: a construct it reads wrongly looks wrong and does nothing else.
class UPDRAFT_SCRIPT_TEXT_EXPORT ScriptLexer
{
public:
    struct Rules;
    static const ScriptLexer* forInterpreter(std::string_view id); // nullptr when it has no rules
    std::vector<ScriptSpan> line(std::u16string_view text, ScriptLexState* state) const;
    std::vector<std::vector<ScriptSpan>> script(std::u16string_view text) const; // every line; for tests and tooling
    const std::vector<std::string>& keywords() const;
    const std::vector<std::string>& builtins() const;

    explicit ScriptLexer(const Rules& rules)
        : m_rules(rules)
    {}

private:
    static std::vector<std::string> list(const char* words);
    static ScriptLexer::Rules shellRules();
    static ScriptLexer::Rules powerShellRules();
    static ScriptLexer::Rules batchRules();
    static ScriptLexer::Rules pythonRules();
    static ScriptLexer::Rules perlRules();
    static ScriptLexer::Rules rubyRules();
    static ScriptLexer::Rules nodeRules();
    static ScriptLexer::Rules appleScriptRules();
    static const std::vector<ScriptLexer::Rules>& rulesTable();

    const Rules& m_rules;
};

} // namespace updraft::fleet
