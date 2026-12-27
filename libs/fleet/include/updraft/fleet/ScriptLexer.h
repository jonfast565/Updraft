#pragma once
#include "updraft/fleet/Export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

enum class ScriptToken
{
    Plain,
    Keyword,
    Builtin,
    Variable,
    String,
    Number,
    Comment,
    Operator,
    Name
};

// A coloured part of one line; offsets are UTF-16 units. Plain text has no span.
struct ScriptSpan
{
    int offset, length;
    ScriptToken kind;

    friend bool operator==(const ScriptSpan& a, const ScriptSpan& b)
    {
        return a.offset == b.offset && a.length == b.length && a.kind == b.kind;
    }
};

// What a line starts inside of: nothing, or a string, comment block or here-document an earlier line opened.
struct UPDRAFT_FLEET_EXPORT ScriptLexState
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
    std::u16string open, close; // Quote and Block; open is set only when the two nest
    char16_t escape = 0;        // Quote: the character that takes the next one as it is
    bool doubled = false;       // Quote: the closing mark written twice stands for itself
    bool manyLines = false;     // Quote: goes on past the end of a line
    bool lineStart = false;     // Block, Quote: closes only at the start of a line
    int depth = 0;              // nesting inside open ... close
    int parts = 0;              // Quote: further parts to come (perl's s{…}{…})
    ScriptToken kind = ScriptToken::Plain;
    std::vector<HereDoc> pending; // opened on this line, or still to be read

    std::uint32_t hash() const;
    friend bool operator==(const ScriptLexState&, const ScriptLexState&) = default;
};

// Splits a script into coloured spans, one line at a time, from a table of rules per language. Each line is read once from
// left to right, without regular expressions, so the time grows with its length whatever the text is. It only colours:
// a construct it reads wrongly looks wrong and does nothing else.
class UPDRAFT_FLEET_EXPORT ScriptLexer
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
    const Rules& m_rules;
};

} // namespace updraft::fleet
