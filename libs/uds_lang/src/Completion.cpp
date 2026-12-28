#include "updraft/uds/Completion.h"

#include "Outline.h"
#include "ScriptText.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/OpSpec.h"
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

void add(Words* to, const Words& more)
{
    to->insert(to->end(), more.begin(), more.end());
}

Completion result(View typed, const Words& offered, const std::string& after = {})
{
    const std::string prefix = base::Text::fromUtf16(typed);
    const std::string low = T::lower(prefix);
    std::set<std::pair<std::string, std::string>> sorted;

    for (const std::string& w : offered)
    {
        if (const std::string lower = T::lower(w); !w.empty() && lower.starts_with(low))
        {
            sorted.insert({ lower, w + after });
        }
    }

    Completion completion;
    completion.length = int(typed.size());

    for (const auto& [key, w] : sorted)
    {
        if (w != prefix)
        {
            completion.words.push_back(w);
        }
    }

    return completion;
}

Words commands(Outline::Where where)
{
    if (where == Outline::Where::CustomPage)
    {
        return { "Field", "PageEnd" };
    }

    Words words = ScriptWords::preprocessor();

    if (where == Outline::Where::Header)
    {
        add(&words, ScriptWords::directives());
        return words;
    }

    for (const OpSpec& op : OpTable::all())
    {
        words.push_back(op.name);
    }

    add(&words, ScriptWords::blockWords());

    for (const std::string& f : ScriptWords::flowWords())
    {
        words.push_back("${" + f + "}");
    }

    words.push_back("SectionEnd");
    words.push_back("FunctionEnd");
    return words;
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

}

bool Completion::nameChar(char16_t c)
{
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'_';
}

// Whether the '$' at `at` stands for itself: the second of "$$".
bool Completion::escaped(View s, std::size_t at)
{
    std::size_t n = 0;

    while (n < at && s[at - 1 - n] == u'$')
    {
        ++n;
    }

    return n % 2 == 1;
}

Completion Completion::at(View script, std::size_t position)
{
    position = std::min(position, script.size());

    const std::size_t newline = position == 0 ? View::npos : script.rfind(u'\n', position - 1);
    const std::size_t start = newline == View::npos ? 0 : newline + 1;
    const View before = script.substr(start, position - start);
    const char16_t next = position < script.size() ? script[position] : u'\n';
    const Outline outline(script, start);

    bool commented = outline.commented;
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

    const auto reference = Completion::reference(before, at, next, outline);

    return reference ? *reference : word(before, outline);
}

std::optional<Completion> Completion::reference(View before, std::size_t at, char16_t next, const Outline& outline)
{
    const View typed = before.substr(at);

    if (at >= 2 && before[at - 1] == u'{' && before[at - 2] == u'$' && !escaped(before, at - 2))
    {
        Words words = outline.defines;

        words.insert(words.end(), { "OS", "ARCH" });
        add(&words, ScriptWords::predicates());

        if (Lexer::trimmed(before.substr(0, at - 2)).empty())
        {
            add(&words, ScriptWords::flowWords());
        }

        return result(typed, words, next == u'}' ? "" : "}");
    }

    const bool parenthesis = at >= 2 && before[at - 1] == u'(' && before[at - 2] == u'$';
    if ((at >= 1 && before[at - 1] == u'$' && !escaped(before, at - 1)) || parenthesis)
    {
        Words words = ScriptWords::builtinVariables();

        add(&words, outline.variables);
        return result(typed, words, parenthesis && next != u')' ? ")" : "");
    }

    return std::nullopt;
}

Completion Completion::word(View before, const Outline& outline)
{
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
        return result(word, commands(outline.where));
    }

    const std::string command = T::lower(base::Text::fromUtf16(tokens[0].text)).substr(0, tokens[0].text.find(u'.'));

    if (word.starts_with(u'/'))
    {
        Words flags = ScriptWords::flags(command);

        const auto matches = [&](const std::string& f)
        {
            const auto files = [&](const auto& t)
            {
                return T::ieq(base::Text::fromUtf16(t.text), f);
            };

            return std::any_of(tokens.begin(), tokens.begin() + std::ptrdiff_t(index), files);
        };

        std::erase_if(flags, matches);
        return result(word, flags);
    }

    const Words words = arguments(outline, command, T::lower(base::Text::fromUtf16(tokens[index - 1].text)), index);

    return words.empty() && fresh ? result(word, ScriptWords::flags(command)) : result(word, words);
}

} // namespace updraft::uds
