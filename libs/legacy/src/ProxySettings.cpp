#include "updraft/legacy/ProxySettings.h"

#include "Entry.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Proxy.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>

namespace updraft::legacy
{

using base::Text;

// One entry for everything, or one for each kind: then only http's counts.
ProxySettings ProxySettings::fromWindows(std::string_view servers, std::string_view override)
{
    ProxySettings settings;

    for (const std::string& entry : Entry::list(servers))
    {
        const std::size_t equals = entry.find('=');

        if (equals != std::string::npos && Text::lower(entry.substr(0, equals)) != "http")
        {
            continue;
        }

        if (!settings.http)
        {
            settings.http = Entry::read(equals == std::string::npos ? entry : entry.substr(equals + 1));
        }
    }

    for (const std::string& entry : Entry::list(override))
    {
        if (Text::lower(entry) == "<local>")
        {
            settings.simpleNames = true;
        }
        else
        {
            settings.exceptions.push_back(entry);
        }
    }

    return settings;
}

bool ProxySettings::loopback(const std::string& server)
{
    const auto ip = Address::ipv4(server);

    return server == "localhost" || (ip && *ip >> 24 == 127);
}

std::optional<Proxy> ProxySettings::forServer(const std::string& server) const
{
    return !http || loopback(server) || excepted(server) ? std::nullopt : http;
}

bool ProxySettings::excepted(const std::string& server) const
{
    if (simpleNames && server.find('.') == std::string::npos)
    {
        return true;
    }

    const auto files = [&](const std::string& e)
    {
        return inNetwork(server, e) || matches(e, server);
    };

    return std::any_of(exceptions.begin(), exceptions.end(), files);
}

// "*" stands for anything; capitals do not matter.
bool ProxySettings::matches(std::string_view pattern, std::string_view name)
{
    const std::string lower = Text::lower(pattern);
    const std::string text = Text::lower(name);
    std::size_t at = 0;

    std::size_t in = 0;
    std::size_t star = std::string::npos;
    std::size_t from = 0;
    while (in < text.size())
    {
        if (at < lower.size() && lower[at] == '*')
        {
            star = at++;
            from = in;
        }
        else if (at < lower.size() && lower[at] == text[in])
        {
            ++at;
            ++in;
        }
        else if (star != std::string::npos)
        {
            at = star + 1;
            in = ++from;
        }
        else
        {
            return false;
        }
    }

    return lower.find_first_not_of('*', at) == std::string::npos;
}

// Mac OS X's "169.254/16": the numbers left out are 0.
bool ProxySettings::inNetwork(const std::string& server, const std::string& network)
{
    const std::size_t slash = network.find('/');
    const auto ip = Address::ipv4(server);

    if (!ip || slash == std::string::npos)
    {
        return false;
    }

    std::string base = network.substr(0, slash);

    for (auto dots = std::count(base.begin(), base.end(), '.'); dots < 3; ++dots)
    {
        base += ".0";
    }

    const auto net = Address::ipv4(base);
    const std::string bits = network.substr(slash + 1);

    if (!net || bits.empty() || bits.size() > 2 || bits.find_first_not_of("0123456789") != std::string::npos)
    {
        return false;
    }

    const int n = std::atoi(bits.c_str());

    if (n > 32)
    {
        return false;
    }

    const std::uint32_t mask = n == 0 ? 0 : 0xffffffffu << (32 - n);

    return (*ip & mask) == (*net & mask);
}

} // namespace updraft::legacy
