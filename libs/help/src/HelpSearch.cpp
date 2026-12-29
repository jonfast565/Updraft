#include "updraft/help/HelpSearch.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::help
{

using base::Text;

std::vector<HelpHit> HelpSearch::find(const HelpBook& book, std::string_view words)
{
    std::vector<std::string> wanted = Text::split(Text::lowerUnicode(words.substr(0, 200)), ' ');

    std::erase(wanted, std::string());

    std::vector<HelpHit> out;

    if (wanted.empty())
    {
        return out;
    }

    for (const HelpTopic& topic : book.topics())
    {
        if (HelpHit hit = look(topic, wanted); hit.topic)
        {
            out.push_back(std::move(hit));
        }
    }

    const auto better = [](const HelpHit& a, const HelpHit& b)
    {
        return a.score > b.score;
    };

    std::ranges::stable_sort(out, better);
    return out;
}

// Links as their words, emphasis and headings without their marks.
std::string HelpSearch::plain(std::string_view line)
{
    std::string out;

    const std::string text = Text::trimmed(line);
    std::size_t from = text.find_first_not_of("#->|");
    for (std::size_t i = from == std::string::npos ? text.size() : from; i < text.size(); ++i)
    {
        if (text[i] == ']' && i + 1 < text.size() && text[i + 1] == '(')
        {
            i = std::min(text.find(')', i), text.size());
            continue;
        }

        const bool mark = text[i] == '*' || text[i] == '`' || text[i] == '[' ||
                          (text[i] == '!' && i + 1 < text.size() && text[i + 1] == '[');
        if (!mark)
        {
            out += text[i];
        }
    }

    return Text::trimmed(out);
}

HelpHit HelpSearch::look(const HelpTopic& topic, const std::vector<std::string>& words)
{
    constexpr int kInTitle = 100;
    constexpr int kInHeading = 10;

    HelpHit hit
    {
        .topic = &topic,
        .score = 0,
        .line = {}
    };

    const std::string title = Text::lowerUnicode(topic.title);
    const std::vector<std::string> lines = Text::split(topic.text, '\n');
    for (const std::string& word : words)
    {
        int score = kInTitle * count(title, word);

        for (const std::string& line : lines)
        {
            const std::string text = plain(line);
            const int here = count(Text::lowerUnicode(text), word);

            score += line.starts_with('#') ? kInHeading * here : here;

            if (here > 0 && hit.line.empty() && !line.starts_with('#'))
            {
                hit.line = text;
            }
        }

        if (score == 0)
        {
            return {};
        }

        hit.score += score;
    }

    return hit;
}

int HelpSearch::count(std::string_view text, std::string_view word)
{
    int n = 0;

    for (std::size_t at = text.find(word); at != std::string_view::npos; at = text.find(word, at + word.size()))
    {
        ++n;
    }

    return n;
}

} // namespace updraft::help
