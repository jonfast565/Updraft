// +--------------------------------------------------------------------------------------------------+
// | File:        LineColours.h                                                                       |
// | Description: Reads one line from left to right.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/code_edit/CodeLanguage.h"
#include "updraft/code_edit/ScriptLanguage.h"
#include "updraft/script_text/ScriptLexState.h"

#include <algorithm>

namespace updraft::ide_ui
{

// Reads one line from left to right. A state's Block is an open /* */, its `parts` a line that goes on from the one
// before.
class LineColours
{
    using Kind = code_edit::ScriptToken;
    using View = std::u16string_view;
    using State = fleet::ScriptLexState;

    static bool nameChar(char16_t c)
    {
        return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'_';
    }

    static bool quote(char16_t c) { return c == u'"' || c == u'\'' || c == u'`'; }

public:
    LineColours(View text, State* state)
        : m_text(text),
          m_state(state)
    {}

    std::vector<code_edit::ScriptSpan> read();

private:
    void add(std::size_t from, std::size_t to, Kind kind)
    {
        if (to > from && kind != Kind::Plain)
        {
            m_spans.push_back({ int(from), int(to - from), kind });
        }
    }

    void blockComment();

    void word(bool first);

    // Quoted parts, variables and what is between them, to the end of the word.
    void pieces();

    void quotedText(char16_t q);

    // $NAME, $(NAME), ${NAME} and escapes. False when the '$' at m_at starts none.
    bool variable(Kind around);

    static bool has(const std::vector<std::string>& list, const std::string& w)
    {
        const auto matches = [&](const std::string& x)
        {
            return base::Text::equalsIgnoreCase(x, w);
        };

        return std::ranges::any_of(list, matches);
    }

    static Kind wordKind(View text, bool first);

    View m_text;
    State* m_state;
    std::size_t m_at = 0;
    std::vector<code_edit::ScriptSpan> m_spans;
};

} // namespace updraft::ide_ui
