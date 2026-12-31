// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptLexState.h                                                                    |
// | Description: What a line starts inside of: nothing, or a string, comment block or here-document  |
// |              an earlier line opened.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/script_text/Export.h"
#include "updraft/script_text/ScriptToken.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::fleet
{

// What a line starts inside of: nothing, or a string, comment block or here-document an earlier line opened.
struct UPDRAFT_SCRIPT_TEXT_EXPORT ScriptLexState
{
    enum class In
    {
        Code,
        Quote,
        Block,
        HereDoc,
        Rest
    }; // Rest: to the end of the file (__END__)

    struct HereDoc
    {
        std::u16string end;
        bool indented = false; // the end may have white space before it

        friend bool operator==(const HereDoc& a, const HereDoc& b)
        {
            return a.end == b.end && a.indented == b.indented;
        }
    };

    In in = In::Code;
    // Quote and Block; open is set only when the two nest
    std::u16string open;
    std::u16string close;
    char16_t escape = 0;    // Quote: the character that takes the next one as it is
    bool doubled = false;   // Quote: the closing mark written twice stands for itself
    bool manyLines = false; // Quote: goes on past the end of a line
    bool lineStart = false; // Block, Quote: closes only at the start of a line
    int depth = 0;          // nesting inside open ... close
    int parts = 0;          // Quote: further parts to come (perl's s{…}{…})
    ScriptToken kind = ScriptToken::Plain;
    std::vector<HereDoc> pending; // opened on this line, or still to be read

    std::uint32_t hash() const;
    friend bool operator==(const ScriptLexState&, const ScriptLexState&) = default;
};

} // namespace updraft::fleet
