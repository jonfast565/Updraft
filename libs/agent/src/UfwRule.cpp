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
    UfwRule r;
    auto w = wordsOf(line);

    if (w.size() < 3 || w[0] != "ufw" || w[1] == "route")
    {
        return r;
    }

    r.allow = w[1] == "allow" || w[1] == "limit";
    w.erase(w.begin(), w.begin() + 2);

    if (w[0] == "out")
    {
        return r;
    }

    r.in = true;

    if (w[0] == "in")
    {
        w.erase(w.begin());
    }

    if (w.size() > 1 && w[0] == "on")
    {
        r.bound = w[1] == "lo";
        w.erase(w.begin(), w.begin() + 2);
    }

    if (!w.empty() && w[0].starts_with("log"))
    {
        w.erase(w.begin());
    }

    const auto after = [&w](std::string_view word, std::size_t from)
    {
        for (std::size_t i = from; i + 1 < w.size(); ++i)
        {
            if (w[i] == word)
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
            r.ports = w[port];
        }

        if (app)
        {
            r.app = joined(w, app);
        }

        if (proto)
        {
            r.protocol = w[proto];
        }

        return r;
    }

    const std::string what = joined(w, 0);
    const std::size_t slash = what.find('/');
    if (!what.empty() && what[0] >= '0' && what[0] <= '9')
    {
        r.ports = what.substr(0, slash);
        r.protocol = slash == std::string::npos ? "" : what.substr(slash + 1);
    }
    else
    {
        r.app = what;
    }

    return r;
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
