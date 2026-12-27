#include "UfwRule.h"

#include "updraft/base/Text.h"

#include <cstddef>

namespace updraft::agent
{

std::vector<std::string> UfwRule::wordsOf(std::string_view line)
{
    std::vector<std::string> out;

    for (std::string& w : base::Text::split(base::Text::replaceAll(line, "\t", " "), ' '))
    {
        if (!w.empty())
        {
            out.push_back(std::move(w));
        }
    }

    return out;
}

UfwRule UfwRule::of(const std::string& line)
{
    UfwRule rule;
    auto words = wordsOf(line);

    if (words.size() < 3 || words[0] != "ufw" || words[1] == "route")
    {
        return rule;
    }

    rule.allow = words[1] == "allow" || words[1] == "limit";
    words.erase(words.begin(), words.begin() + 2);

    if (words[0] == "out")
    {
        return rule;
    }

    rule.in = true;

    if (words[0] == "in")
    {
        words.erase(words.begin());
    }

    if (words.size() > 1 && words[0] == "on")
    {
        rule.bound = words[1] == "lo";
        words.erase(words.begin(), words.begin() + 2);
    }

    if (!words.empty() && words[0].starts_with("log"))
    {
        words.erase(words.begin());
    }

    const auto after = [&words](std::string_view word, std::size_t from)
    {
        for (std::size_t i = from; i + 1 < words.size(); ++i)
        {
            if (words[i] == word)
            {
                return i + 1;
            }
        }

        return std::size_t(0);
    };

    if (after("from", 0) || after("to", 0))
    {
        const std::size_t to = after("to", 0);
        const std::size_t port = to ? after("port", to) : 0;
        const std::size_t app = to ? after("app", to) : 0;
        const std::size_t proto = after("proto", 0);

        if (port)
        {
            rule.ports = words[port];
        }

        if (app)
        {
            rule.app = joined(words, app);
        }

        if (proto)
        {
            rule.protocol = words[proto];
        }

        return rule;
    }

    const std::string what = joined(words, 0);
    const std::size_t slash = what.find('/');
    if (!what.empty() && what[0] >= '0' && what[0] <= '9')
    {
        rule.ports = what.substr(0, slash);
        rule.protocol = slash == std::string::npos ? "" : what.substr(slash + 1);
    }
    else
    {
        rule.app = what;
    }

    return rule;
}

std::string UfwRule::joined(const std::vector<std::string>& w, std::size_t from)
{
    std::string all;

    for (std::size_t i = from; i < w.size() && w[i] != "comment"; ++i)
    {
        all += (all.empty() ? "" : " ") + w[i];
    }

    return base::Text::replaceAll(all, "'", "");
}

} // namespace updraft::agent
