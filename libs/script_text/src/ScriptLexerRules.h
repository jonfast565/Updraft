// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptLexerRules.h                                                                  |
// | Description: What the highlighter knows of one script language: words, comments, quotes and      |
// |              other rules.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/script_text/ScriptLexer.h"
#include "updraft/script_text/ScriptToken.h"

#include <unordered_set>

namespace updraft::fleet
{

struct ScriptLexer::Rules
{
    using T = ScriptToken;
    using View = std::u16string_view;

    enum class Vars
    {
        None,
        Shell,
        PowerShell,
        Batch,
        Perl,
        Ruby
    };
    enum class Here
    {
        None,
        Shell,
        PowerShell,
        Perl,
        Ruby
    };

    struct Quote
    {
        View open;
        View close;
        char16_t escape;
        bool doubled;
        bool manyLines;
    };

    struct Block
    {
        View open;
        View close;
        bool atLineStart;
        bool nests;
        T kind;
    };

    std::vector<std::string> ids;
    std::vector<std::string> keywords;
    std::vector<std::string> builtins;
    // the same, in lower case where case does not count
    std::unordered_set<std::string> keywordSet;
    std::unordered_set<std::string> builtinSet;
    bool ignoreCase = false;
    std::vector<View> comments;
    bool commentStartsWord = false; // shells: a # inside a word is not a comment
    std::vector<Quote> quotes;
    std::vector<Block> blocks;
    std::vector<View> endMarks; // a line that ends the program: the rest of the file is data
    Vars vars = Vars::None;
    Here here = Here::None;
    View operators;
    View wordExtra;               // characters besides letters, digits and _ that go on a word
    char16_t escape = 0;          // outside strings: takes the next character as it is
    std::vector<View> quoteWords; // perl: q, qq, m, s ... followed by a delimiter
    bool regexes = false;         // a / where a value is expected starts a pattern
    bool percentQuotes = false;   // ruby: %w[...]
    bool dashWords = false;       // PowerShell: -eq is an operator, -Name a parameter, Get-Item a command
    bool batchLines = false;      // rem and :label
    bool decorators = false;      // python: @name
};

} // namespace updraft::fleet
