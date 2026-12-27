#include "updraft/legacy/Proxy.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/legacy/Address.h"

#include <algorithm>
#include <cstdlib>

namespace updraft::legacy
{

using base::Text;
using base::Url;

namespace
{

class Entry
{
public:
    // "server", "server:80" or "http://server:80"
    static std::optional<Proxy> read(std::string s)
    {
        if (const std::size_t scheme = s.find("://"); scheme != std::string::npos)
        {
            if (Text::lower(s.substr(0, scheme)) != "http")
            {
                return std::nullopt;
            }

            s.erase(0, scheme + 3);
        }

        while (!s.empty() && s.back() == '/')
        {
            s.pop_back();
        }

        Proxy p;
        const std::size_t colon = s.find(':');
        p.server = Text::lower(s.substr(0, colon));

        if (colon != std::string::npos && !number(s.substr(colon + 1), &p.port))
        {
            return std::nullopt;
        }

        const auto plain = [](unsigned char c)
        {
            return std::isalnum(c) || c == '-' || c == '.' || c == '_';
        };

        if (p.server.empty() || !std::all_of(p.server.begin(), p.server.end(), plain))
        {
            return std::nullopt;
        }

        return p;
    }

    static std::vector<std::string> list(std::string_view all)
    {
        std::vector<std::string> out;

        for (const std::string& part : Text::split(Text::replaceAll(std::string(all), " ", ";"), ';'))
        {
            if (!part.empty())
            {
                out.push_back(part);
            }
        }

        return out;
    }

private:
    static bool number(const std::string& s, int* port)
    {
        if (s.empty() || s.size() > 5 || s.find_first_not_of("0123456789") != std::string::npos)
        {
            return false;
        }

        *port = std::atoi(s.c_str());
        return *port > 0 && *port < 65536;
    }
};

} // namespace

std::optional<Proxy> Proxy::parse(std::string_view text, std::string* why)
{
    if (text == "none")
    {
        return Proxy{};
    }

    const auto url = Url::parse(text);

    if (url && url->scheme() == "socks5")
    {
        *why = "proxy: SOCKS cannot be used here, only http://server:port";
        return std::nullopt;
    }

    auto p = url && url->scheme() == "http" ? Entry::read(url->host()) : std::nullopt;
    const std::string info = url ? url->userInfo() : std::string();
    const std::size_t colon = info.find(':');
    if (p)
    {
        p->port = url->port() > 0 ? url->port() : 3128;
        p->user = Url::percentDecode(info.substr(0, colon));

        if (colon != std::string::npos)
        {
            p->password = Url::percentDecode(info.substr(colon + 1));
        }

        return p;
    }

    *why = "proxy must look like http://server:port";
    return std::nullopt;
}

std::string Proxy::authorization() const
{
    return user.empty() ? std::string() : "Basic " + base::Crypto::toBase64(user + ":" + password);
}

// One entry for everything, or one for each kind: then only http's counts.
ProxySettings ProxySettings::fromWindows(std::string_view servers, std::string_view override)
{
    ProxySettings s;

    for (const std::string& entry : Entry::list(servers))
    {
        const std::size_t equals = entry.find('=');

        if (equals != std::string::npos && Text::lower(entry.substr(0, equals)) != "http")
        {
            continue;
        }

        if (!s.http)
        {
            s.http = Entry::read(equals == std::string::npos ? entry : entry.substr(equals + 1));
        }
    }

    for (const std::string& entry : Entry::list(override))
    {
        if (Text::lower(entry) == "<local>")
        {
            s.simpleNames = true;
        }
        else
        {
            s.exceptions.push_back(entry);
        }
    }

    return s;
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

    return std::any_of(exceptions.begin(), exceptions.end(),
                       [&](const std::string& e)
                       {
                           return inNetwork(server, e) || matches(e, server);
                       });
}

// "*" stands for anything; capitals do not matter.
bool ProxySettings::matches(std::string_view pattern, std::string_view name)
{
    const std::string p = Text::lower(pattern), n = Text::lower(name);
    std::size_t at = 0, in = 0, star = std::string::npos, from = 0;

    while (in < n.size())
    {
        if (at < p.size() && p[at] == '*')
        {
            star = at++;
            from = in;
        }
        else if (at < p.size() && p[at] == n[in])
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

    return p.find_first_not_of('*', at) == std::string::npos;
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
