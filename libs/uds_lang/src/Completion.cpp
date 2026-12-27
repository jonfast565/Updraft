#include "updraft/uds/Completion.h"

#include "ScriptText.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/OpTable.h"
#include "updraft/uds/ScriptWords.h"

#include <algorithm>
#include <set>

namespace updraft::uds
{

namespace
{

using T = ScriptText;
using View = std::u16string_view;
using Words = std::vector<std::string>;

// What the script says before the cursor's line, and the names it declares anywhere.
class Outline
{
public:
    enum class Where
    {
        Header,
        Block,
        CustomPage
    };

    Outline(View script, std::size_t lineStart)
    {
        bool inBlockComment = false;
        for (std::size_t at = 0; at <= script.size();)
        {
            const std::size_t end = std::min(script.find(u'\n', at), script.size());

            if (at == lineStart)
            {
                where = m_now;
                commented = inBlockComment;
            }

            read(Lexer::tokenize16(Lexer::stripComments16(script.substr(at, end - at), &inBlockComment)));
            at = end + 1;
        }
    }

    Where where = Where::Header;
    bool commented = false;
    Words variables, defines, functions, checks;

private:
    void read(const std::vector<Lexer::Token16>& t)
    {
        if (t.empty())
        {
            return;
        }

        const auto word = [&t](std::size_t i)
        {
            return i < t.size() ? base::Text::fromUtf16(t[i].text) : std::string();
        };

        const std::string command = T::lower(word(0)).substr(0, word(0).find('.'));

        if (command == "section" || command == "function")
        {
            m_now = Where::Block;
        }

        if (command == "sectionend" || command == "functionend" || command == "pageend")
        {
            m_now = Where::Header;
        }

        if (command == "page" && T::ieq(word(1), "custom"))
        {
            m_now = Where::CustomPage;
        }

        if (command == "function")
        {
            functions.push_back(word(1));
        }

        if (command == "langstring")
        {
            variables.push_back(word(1));
        }

        if (command == "!define")
        {
            defines.push_back(word(1));
        }

        if (command == "field" && T::ieq(word(1), "check"))
        {
            checks.push_back(word(2));
        }

        if (command == "var")
        {
            for (std::size_t i = 1; i < t.size(); ++i)
            {
                if (!word(i).starts_with('/'))
                {
                    variables.push_back(word(i));
                }
            }
        }
    }

    Where m_now = Where::Header;
};

bool nameChar(char16_t c)
{
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'_';
}

void add(Words* to, const Words& more)
{
    to->insert(to->end(), more.begin(), more.end());
}

Completion result(View typed, const Words& offered, const std::string& after = {})
{
    const std::string prefix = base::Text::fromUtf16(typed), low = T::lower(prefix);
    std::set<std::pair<std::string, std::string>> sorted;

    for (const std::string& w : offered)
    {
        if (const std::string l = T::lower(w); !w.empty() && l.starts_with(low))
        {
            sorted.insert({ l, w + after });
        }
    }

    Completion c;
    c.length = int(typed.size());

    for (const auto& [key, w] : sorted)
    {
        if (w != prefix)
        {
            c.words.push_back(w);
        }
    }

    return c;
}

// Whether the '$' at `at` stands for itself: the second of "$$".
bool escaped(View s, std::size_t at)
{
    std::size_t n = 0;

    while (n < at && s[at - 1 - n] == u'$')
    {
        ++n;
    }

    return n % 2 == 1;
}

Words commands(Outline::Where where)
{
    if (where == Outline::Where::CustomPage)
    {
        return { "Field", "PageEnd" };
    }

    Words w = ScriptWords::preprocessor();

    if (where == Outline::Where::Header)
    {
        add(&w, ScriptWords::directives());
        return w;
    }

    for (const OpSpec& op : OpTable::all())
    {
        w.push_back(op.name);
    }

    add(&w, ScriptWords::blockWords());

    for (const std::string& f : ScriptWords::flowWords())
    {
        w.push_back("${" + f + "}");
    }

    w.push_back("SectionEnd");
    w.push_back("FunctionEnd");
    return w;
}

// The words an argument can be, by the command and what is before it.
Words arguments(const Outline& o, const std::string& command, const std::string& previous, std::size_t index)
{
    if (command == "call" || previous == "/validate")
    {
        return o.functions;
    }

    if (command == "field" && previous == "/if")
    {
        return o.checks;
    }

    if (command == "activation" && previous == "/key")
    {
        return o.variables;
    }

    if (command == "field" && index == 2)
    {
        return o.variables;
    }

    return index == 1 ? ScriptWords::firstArgument(command) : Words();
}

} // namespace

Completion Completion::at(View script, std::size_t position)
{
    position = std::min(position, script.size());
    const std::size_t newline = position == 0 ? View::npos : script.rfind(u'\n', position - 1);
    const std::size_t start = newline == View::npos ? 0 : newline + 1;
    const View before = script.substr(start, position - start);
    const char16_t next = position < script.size() ? script[position] : u'\n';
    const Outline o(script, start);

    bool commented = o.commented;
    const std::u16string code = Lexer::stripComments16(before, &commented);
    if (commented || code != before)
    {
        return {};
    }

    std::size_t at = before.size();

    while (at > 0 && nameChar(before[at - 1]))
    {
        --at;
    }

    const View typed = before.substr(at);

    if (at >= 2 && before[at - 1] == u'{' && before[at - 2] == u'$' && !escaped(before, at - 2))
    {
        Words w = o.defines;
        w.insert(w.end(), { "OS", "ARCH" });
        add(&w, ScriptWords::predicates());

        if (Lexer::trimmed(before.substr(0, at - 2)).empty())
        {
            add(&w, ScriptWords::flowWords());
        }

        return result(typed, w, next == u'}' ? "" : "}");
    }

    const bool parenthesis = at >= 2 && before[at - 1] == u'(' && before[at - 2] == u'$';
    if ((at >= 1 && before[at - 1] == u'$' && !escaped(before, at - 1)) || parenthesis)
    {
        Words w = ScriptWords::builtinVariables();
        add(&w, o.variables);
        return result(typed, w, parenthesis && next != u')' ? ")" : "");
    }

    std::string open;
    const auto tokens = Lexer::tokenize16(before, &open);

    if (!open.empty())
    {
        return {}; // in the middle of a text
    }

    const bool fresh = before.empty() || Lexer::isSpace(before.back());
    const std::size_t index = tokens.size() - (fresh ? 0 : 1);
    const View word = fresh ? View() : before.substr(std::size_t(tokens.back().col) - 1);

    if (index == 0)
    {
        return result(word, commands(o.where));
    }

    const std::string command = T::lower(base::Text::fromUtf16(tokens[0].text)).substr(0, tokens[0].text.find(u'.'));

    if (word.starts_with(u'/'))
    {
        Words flags = ScriptWords::flags(command);
        std::erase_if(flags,
                      [&](const std::string& f)
                      {
                          return std::any_of(tokens.begin(), tokens.begin() + std::ptrdiff_t(index),
                                             [&](const auto& t)
                                             {
                                                 return T::ieq(base::Text::fromUtf16(t.text), f);
                                             });
                      });
        return result(word, flags);
    }

    const Words w = arguments(o, command, T::lower(base::Text::fromUtf16(tokens[index - 1].text)), index);
    return w.empty() && fresh ? result(word, ScriptWords::flags(command)) : result(word, w);
}

} // namespace updraft::uds
