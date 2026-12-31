// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptLine.h                                                                        |
// | Description: One line of a script for whoever changes it: its words, how much of it is code, and |
// |              where it names a variable.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../ScriptText.h"
#include "updraft/uds/Lexer.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

// One line of a script for whoever changes it: its words, how much of it is code, and where it names a variable.
struct ScriptLine
{
    std::u16string raw;
    std::vector<Lexer::Token16> tokens; // of its code
    std::size_t code = 0;               // how much of `raw` is code: a comment may follow
    std::string command;                // lower case, without an OS suffix
    bool whole = true;                  // one logical line, with no block comment in it
    bool inMacro = false;
    int conditions = 0; // the !if it is inside of

    void parse(std::u16string_view text)
    {
        std::string open;

        tokens = Lexer::tokenize16(text, &open);
        whole = open.empty() && raw.starts_with(text);
        code = whole ? text.size() : 0;

        while (code > 0 && Lexer::isSpace(raw[code - 1]))
        {
            --code;
        }

        command = ScriptText::lower(word(0)).substr(0, word(0).find('.'));
    }

    static ScriptLine of(const std::string& text)
    {
        ScriptLine line;
        line.raw = base::Text::toUtf16(text);
        bool comment = false;

        line.parse(Lexer::stripComments16(line.raw, &comment));
        return line;
    }

    std::string word(std::size_t i) const { return i < tokens.size() ? utf8(tokens[i].text) : std::string(); }

    std::u16string_view codeText() const { return std::u16string_view(raw).substr(0, code); }

    std::string indent() const
    {
        return tokens.empty() ? std::string()
                              : utf8(std::u16string_view(raw).substr(0, std::size_t(tokens[0].col) - 1));
    }

    std::string tail() const { return utf8(std::u16string_view(raw).substr(code)); }

    // Where the variable is named, bare (Var, Field, Activation) or after a '$'.
    std::vector<std::size_t> uses(const std::string& variable) const
    {
        if (!whole)
        {
            return references(raw, variable);
        }

        std::vector<std::size_t> at = references(codeText(), variable);

        const auto bare = [&](std::size_t i)
        {
            if (i < tokens.size() && !tokens[i].startsQuoted && ScriptText::ieq(word(i), variable))
            {
                at.push_back(std::size_t(tokens[i].col) - 1);
            }
        };

        if (command == "field")
        {
            bare(2);
        }

        for (std::size_t i = 1; i < tokens.size(); ++i)
        {
            const std::string before = ScriptText::lower(word(i - 1));

            if (command == "var" || (command == "field" && before == "/if") ||
                (command == "activation" && before == "/key"))
            {
                bare(i);
            }

            if (command == "activation" && before == "/out")
            {
                listed(i, variable, &at);
            }
        }

        std::sort(at.begin(), at.end());
        at.erase(std::unique(at.begin(), at.end()), at.end());
        return at;
    }

    static std::string utf8(std::u16string_view s);
    static bool nameChar(char16_t c);
    // The places in `code` that name the variable: $NAME and $(NAME), not $$NAME or an escape.
    static std::vector<std::size_t> references(std::u16string_view code, const std::string& variable);

private:
    // /out "A|B"
    void listed(std::size_t token, const std::string& variable, std::vector<std::size_t>* at) const
    {
        const std::size_t from = std::size_t(tokens[token].col) - 1;
        for (std::size_t i = from; i < code; ++i)
        {
            std::size_t to = i;

            while (to < code && nameChar(raw[to]))
            {
                ++to;
            }

            if (to > i && ScriptText::ieq(utf8(std::u16string_view(raw).substr(i, to - i)), variable))
            {
                at->push_back(i);
            }

            i = std::max(i, to);

            if (i < code && Lexer::isSpace(raw[i]))
            {
                return;
            }
        }
    }
};

} // namespace updraft::uds
