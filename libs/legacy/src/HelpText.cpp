#include "updraft/legacy/HelpText.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::legacy
{

std::vector<HelpText::Topic> HelpText::topics()
{
    std::vector<Topic> all;

    for (const Article* a = s_articles; a->name; ++a)
    {
        const std::string_view text = a->markdown;
        const std::size_t end = text.find('\n'); // "# Title" is the first line

        all.push_back({ a->name, std::string(text.substr(2, end - 2)), plain(text.substr(end)) });
    }

    return all;
}

int HelpText::of(Contents::Tab tab)
{
    static constexpr std::string_view kNames[Contents::kTabs] =
    {
        "updates", "get-software", "history", "this-computer", "this-computer", "files"
    };

    for (int i = 0; s_articles[i].name; ++i)
    {
        if (s_articles[i].name == kNames[int(tab)])
        {
            return i;
        }
    }

    return 0;
}

std::string HelpText::line(std::string_view markdown)
{
    std::string out;

    while (!markdown.empty())
    {
        if (markdown.starts_with("**"))
        {
            markdown.remove_prefix(2);
            continue;
        }

        if (markdown.starts_with("](")) // the rest of a link
        {
            markdown.remove_prefix(std::min(markdown.find(')') + 1, markdown.size()));
            continue;
        }

        if (markdown.front() != '[')
        {
            out += markdown.front();
        }

        markdown.remove_prefix(1);
    }

    return out;
}

// The articles are ASCII.
std::string HelpText::upper(std::string text)
{
    const auto convert = [](char c)
    {
        return c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
    };

    std::ranges::transform(text, text.begin(), convert);
    return text;
}

std::string HelpText::plain(std::string_view markdown)
{
    std::string out;

    bool asked = false; // the answer goes right below its question
    while (!markdown.empty())
    {
        const std::size_t end = std::min(markdown.find('\n'), markdown.size());
        std::string_view text = markdown.substr(0, end);

        markdown.remove_prefix(std::min(end + 1, markdown.size()));

        if (asked && text.empty())
        {
            asked = false;
            continue;
        }

        const bool part = text.starts_with("## ");

        asked = text.starts_with("### ");

        text.remove_prefix(std::min(text.find_first_not_of('#'), text.size()));
        out += part ? upper(line(text.substr(1))) : line(text.substr(text.starts_with(' ') ? 1 : 0));
        out += '\n';
    }

    return base::Text::trimmed(out);
}

} // namespace updraft::legacy
