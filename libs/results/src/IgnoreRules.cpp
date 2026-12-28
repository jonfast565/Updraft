#include "updraft/results/IgnoreRules.h"

#include "updraft/base/Text.h"

#include <cctype>
#include <cstddef>

namespace updraft::results
{

using base::Text;

// Every `what` in `s` (letters of either case) replaced by a mark, where it stands as a word of its own.
void IgnoreRules::replaceWord(std::string* s, const std::string& what)
{
    if (what.size() < 3)
    {
        return; // too short to be told from ordinary text
    }

    const auto word = [](char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) != 0;
    };

    const std::string want = Text::lower(what);
    std::string low = Text::lower(*s);
    std::string out;
    std::size_t from = 0;

    for (std::size_t at = low.find(want); at != std::string::npos; at = low.find(want, at))
    {
        const std::size_t end = at + want.size();

        if ((at > 0 && word(low[at - 1])) || (end < low.size() && word(low[end])))
        {
            ++at;
            continue;
        }

        out.append(*s, from, at - from).append("\x01");
        from = at = end;
    }

    *s = out.append(*s, from, std::string::npos);
}

void IgnoreRules::replaceAfter(std::string* s, const std::string& prefix)
{
    if (prefix.empty())
    {
        return;
    }

    std::string out;
    std::size_t from = 0;

    for (std::size_t at = s->find(prefix); at != std::string::npos; at = s->find(prefix, from))
    {
        std::size_t end = at + prefix.size();

        out.append(*s, from, end - from).append("\x01");

        while (end < s->size() && !std::isspace(static_cast<unsigned char>((*s)[end])))
        {
            ++end;
        }

        from = end;
    }

    *s = out.append(*s, from, std::string::npos);
}

std::string IgnoreRules::text() const
{
    std::vector<std::string> parts;

    if (blanks)
    {
        parts.push_back("trailing blanks");
    }

    if (names)
    {
        parts.push_back("machine names");
    }

    for (const std::string& v : values)
    {
        parts.push_back("what follows “" + v + "”");
    }

    return parts.empty() ? std::string()
                         : "Ignoring " + Text::join(parts, ", ") + ": outputs in one group can differ in that.";
}

std::vector<std::string> IgnoreRules::parse(std::string_view list)
{
    std::vector<std::string> out;

    for (std::string item : Text::split(list, ','))
    {
        item = Text::trimmed(item);

        if (!item.empty() && item.back() == '*')
        {
            item.pop_back(); // "pid *" keeps its space
        }

        if (!item.empty())
        {
            out.push_back(item);
        }
    }

    return out;
}

std::string IgnoreRules::apply(std::string_view line, const Row& row) const
{
    std::string text(line);

    if (names)
    {
        replaceWord(&text, row.name);
        replaceWord(&text, row.name.substr(0, row.name.find('.')));
        replaceWord(&text, row.machine);
    }

    for (const std::string& v : values)
    {
        replaceAfter(&text, v);
    }

    if (blanks)
    {
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
        {
            text.pop_back();
        }
    }

    return text;
}

} // namespace updraft::results
