#include "updraft/io/ProxyRules.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

#include <array>
#include <charconv>
#include <cstdint>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

namespace updraft::io
{

using base::Text;

namespace
{

// An address as 16 bytes (IPv4 in the first 4) and its family; nullopt when `s` is no full address.
struct Address
{
    bool v6 = false;
    std::array<unsigned char, 16> bytes{};
};

std::optional<Address> parseAddress(std::string_view s)
{
    const std::string str(s);
    Address a;

    if (str.find(':') != std::string::npos)
    {
        a.v6 = true;

        if (inet_pton(AF_INET6, str.c_str(), a.bytes.data()) == 1)
        {
            return a;
        }

        return std::nullopt;
    }

    if (inet_pton(AF_INET, str.c_str(), a.bytes.data()) == 1)
    {
        return a;
    }

    return std::nullopt;
}

// "169.254" -> 169.254.0.0 with a default prefix of 16, as QHostAddress::parseSubnet reads a short IPv4 form.
std::optional<std::pair<Address, int>> parseNetwork(std::string_view s)
{
    if (s.find(':') != std::string_view::npos)
    {
        const auto a = parseAddress(s);

        if (!a)
        {
            return std::nullopt;
        }

        return std::pair{ *a, 128 };
    }

    Address a;
    int parts = 0;
    std::size_t at = 0;
    while (at <= s.size() && parts < 4)
    {
        const std::size_t dot = std::min(s.find('.', at), s.size());
        int v = -1;

        const auto [p, ec] = std::from_chars(s.data() + at, s.data() + dot, v);
        if (ec != std::errc{} || p != s.data() + dot || v < 0 || v > 255)
        {
            return std::nullopt;
        }

        a.bytes[std::size_t(parts++)] = static_cast<unsigned char>(v);

        if (dot == s.size())
        {
            return std::pair{ a, parts * 8 };
        }

        at = dot + 1;
    }

    return std::nullopt;
}

// One Windows entry: [tag=][scheme://]host[:port], with its tag (lower case); nullopt for one Qt skips.
std::optional<std::pair<std::string, Proxy>> parseWindowsEntry(std::string_view entry)
{
    std::string_view tag;

    if (const auto eq = entry.find('='); eq != std::string_view::npos)
    {
        tag = entry.substr(0, eq);
        entry.remove_prefix(eq + 1);
    }

    std::string_view scheme = tag;

    if (const auto sep = entry.find("://"); sep != std::string_view::npos)
    {
        scheme = entry.substr(0, sep);
        entry.remove_prefix(sep + 3);
    }

    Proxy p;
    p.port = 8080;

    if (scheme == "socks" || scheme == "socks5")
    {
        p.socks5 = true;
        p.port = 1080;
    }
    else if (!scheme.empty() && scheme != "http" && scheme != "https")
    {
        return std::nullopt;
    }

    if (const auto colon = entry.find(':'); colon != std::string_view::npos)
    {
        int port = -1;

        const auto [ptr, ec] = std::from_chars(entry.data() + colon + 1, entry.data() + entry.size(), port);
        if (ec != std::errc{} || ptr != entry.data() + entry.size() || port < 0 || port > 65535)
        {
            return std::nullopt;
        }

        p.port = port;
        entry = entry.substr(0, colon);
    }

    if (entry.empty())
    {
        return std::nullopt;
    }

    p.host = std::string(entry);
    return std::pair{ Text::lower(tag), p };
}

std::vector<std::string_view> splitList(std::string_view s)
{
    std::vector<std::string_view> out;

    std::size_t at = 0;
    while (at < s.size())
    {
        const std::size_t end = std::min(s.find_first_of(" ;", at), s.size());

        if (end > at)
        {
            out.push_back(s.substr(at, end - at));
        }

        at = end + 1;
    }

    return out;
}

} // namespace

std::string ProxyRules::hostOf(std::string_view url)
{
    const auto u = base::Url::parse(std::string(url));

    if (!u)
    {
        return {};
    }

    std::string h = Text::lower(u->host());

    if (h.size() >= 2 && h.front() == '[' && h.back() == ']')
    {
        h = h.substr(1, h.size() - 2);
    }

    return h;
}

bool ProxyRules::isLocal(std::string_view host)
{
    if (host == "localhost" || host.starts_with("localhost."))
    {
        return true;
    }

    const auto a = parseAddress(host);

    if (!a)
    {
        return false;
    }

    if (!a->v6)
    {
        return a->bytes[0] == 127;
    }

    static const std::array<unsigned char, 16> loopback{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
    return a->bytes == loopback;
}

bool ProxyRules::wildcardMatch(std::string_view pattern, std::string_view text)
{
    // iterative glob with one backtrack point: linear enough for host names
    std::size_t p = 0, t = 0, star = std::string_view::npos, mark = 0;
    const auto same = [](char a, char b)
    {
        return Text::lower(std::string_view(&a, 1)) == Text::lower(std::string_view(&b, 1));
    };

    while (t < text.size())
    {
        if (p < pattern.size() && (pattern[p] == '?' || (pattern[p] != '*' && same(pattern[p], text[t]))))
        {
            ++p;
            ++t;
        }
        else if (p < pattern.size() && pattern[p] == '*')
        {
            star = p++;
            mark = t;
        }
        else if (star != std::string_view::npos)
        {
            p = star + 1;
            t = ++mark;
        }
        else
        {
            return false;
        }
    }

    while (p < pattern.size() && pattern[p] == '*')
    {
        ++p;
    }

    return p == pattern.size();
}

bool ProxyRules::inSubnet(std::string_view host, std::string_view subnet)
{
    const auto addr = parseAddress(host);

    if (!addr)
    {
        return false;
    }

    std::string_view net = subnet;
    std::optional<int> prefix;

    if (const auto slash = subnet.find('/'); slash != std::string_view::npos)
    {
        int v = -1;

        const auto [p, ec] = std::from_chars(subnet.data() + slash + 1, subnet.data() + subnet.size(), v);
        if (ec != std::errc{} || p != subnet.data() + subnet.size())
        {
            return false;
        }

        prefix = v;
        net = subnet.substr(0, slash);
    }

    const auto network = parseNetwork(net);

    if (!network || network->first.v6 != addr->v6)
    {
        return false;
    }

    const int bits = prefix.value_or(network->second);

    if (bits < 0 || bits > (addr->v6 ? 128 : 32))
    {
        return false;
    }

    for (int i = 0; i < bits; ++i)
    {
        const auto byte = std::size_t(i / 8);
        const int mask = 0x80 >> (i % 8);
        if ((addr->bytes[byte] & mask) != (network->first.bytes[byte] & mask))
        {
            return false;
        }
    }

    return true;
}

bool ProxyRules::excluded(const ProxySettings& s, std::string_view host)
{
    if (host.empty())
    {
        return true;
    }

    const bool simple = host.find('.') == std::string_view::npos && host.find(':') == std::string_view::npos;
    if (simple && s.excludeSimpleHosts)
    {
        return true;
    }

    const bool ip = parseAddress(host).has_value();
    for (const std::string& e : s.exceptions)
    {
        if (ip && inSubnet(host, e))
        {
            return true;
        }

        if (wildcardMatch(e, host))
        {
            return true;
        }
    }

    return false;
}

ProxyChoice ProxyRules::choose(const ProxySettings& s, std::string_view url)
{
    const std::string host = hostOf(url);
    if (isLocal(host) || excluded(s, host))
    {
        return ProxyChoice::direct();
    }

    const std::string scheme = Text::lower(url.substr(0, url.find(':')));

    const std::optional<Proxy>& own = scheme == "https" ? s.https : s.http;
    if (own)
    {
        return ProxyChoice::via(*own);
    }

    if (s.socks)
    {
        return ProxyChoice::via(*s.socks);
    }

    if (scheme == "http" && s.https)
    {
        return ProxyChoice::via(*s.https);
    }

    return ProxyChoice::direct();
}

ProxySettings ProxyRules::fromWindows(std::string_view proxyList, std::string_view bypassList)
{
    // A request takes the entry tagged with its scheme; without one, Qt hands over the whole list, so the first entry.
    ProxySettings s;
    std::optional<Proxy> first;

    for (const std::string_view text : splitList(proxyList))
    {
        const auto entry = parseWindowsEntry(text);

        if (!entry)
        {
            continue;
        }

        if (!first)
        {
            first = entry->second;
        }

        if (entry->first == "http")
        {
            s.http = entry->second;
        }
        else if (entry->first == "https")
        {
            s.https = entry->second;
        }
        else if (entry->first == "socks")
        {
            s.socks = entry->second;
        }
    }

    if (!s.http)
    {
        s.http = first;
    }

    if (!s.https)
    {
        s.https = first;
    }

    for (const std::string_view entry : splitList(bypassList))
    {
        if (entry == "<local>")
        {
            s.excludeSimpleHosts = true;
        }
        else
        {
            s.exceptions.emplace_back(entry);
        }
    }

    return s;
}

} // namespace updraft::io
