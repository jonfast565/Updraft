#include "Entry.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Proxy.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdlib>

namespace updraft::legacy
{

std::optional<Proxy> Entry::read(std::string s)
{
    if (const std::size_t scheme = s.find("://"); scheme != std::string::npos)
    {
        if (base::Text::lower(s.substr(0, scheme)) != "http")
        {
            return std::nullopt;
        }

        s.erase(0, scheme + 3);
    }

    while (!s.empty() && s.back() == '/')
    {
        s.pop_back();
    }

    Proxy proxy;
    const std::size_t colon = s.find(':');
    proxy.server = base::Text::lower(s.substr(0, colon));

    if (colon != std::string::npos && !number(s.substr(colon + 1), &proxy.port))
    {
        return std::nullopt;
    }

    const auto plain = [](unsigned char c)
    {
        return std::isalnum(c) || c == '-' || c == '.' || c == '_';
    };

    if (proxy.server.empty() || !std::all_of(proxy.server.begin(), proxy.server.end(), plain))
    {
        return std::nullopt;
    }

    return proxy;
}

std::vector<std::string> Entry::list(std::string_view all)
{
    std::vector<std::string> out;

    for (const std::string& part : base::Text::split(base::Text::replaceAll(std::string(all), " ", ";"), ';'))
    {
        if (!part.empty())
        {
            out.push_back(part);
        }
    }

    return out;
}

bool Entry::number(const std::string& s, int* port)
{
    if (s.empty() || s.size() > 5 || s.find_first_not_of("0123456789") != std::string::npos)
    {
        return false;
    }

    *port = std::atoi(s.c_str());

    return *port > 0 && *port < 65536;
}

} // namespace updraft::legacy
