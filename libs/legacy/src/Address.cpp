#include "updraft/legacy/Address.h"

#include "updraft/base/Redirect.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Url;

// A name or an IPv4 address: what the old systems' networks can look up.
bool Address::plainServer(std::string_view name)
{
    const auto plain = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
    };

    return !name.empty() && name.size() <= 253 && name.front() != '.' && name.front() != '-' &&
           std::all_of(name.begin(), name.end(), plain);
}

std::optional<std::uint32_t> Address::ipv4(std::string_view server)
{
    std::uint32_t all = 0;
    const auto parts = base::Text::split(server, '.');

    if (parts.size() != 4)
    {
        return std::nullopt;
    }

    for (const std::string& p : parts)
    {
        if (p.empty() || p.size() > 3 || p.find_first_not_of("0123456789") != std::string::npos || std::stoi(p) > 255)
        {
            return std::nullopt;
        }

        all = all << 8 | std::uint32_t(std::stoi(p));
    }

    return all;
}

std::optional<Address> Address::parse(std::string_view text, const Paths& paths, std::string* why, bool secure)
{
    const auto fail = [why](const char* problem)
    {
        *why = problem;

        return std::nullopt;
    };

    const auto url = Url::parse(text);

    if (!url)
    {
        return fail("source.url must be a file:, http: or gopher: address, such as file:///D:/updates");
    }

    Address address(paths);

    if (url->scheme() == "https" && !secure)
    {
        return fail("source.url cannot be https: here. Use http: or gopher:, the signatures protect the updates");
    }

    if (url->scheme() != "http" && url->scheme() != "https" && url->scheme() != "gopher")
    {
        const auto folder = paths.fromFileUrl(text, why);

        if (!folder)
        {
            return std::nullopt;
        }

        address.m_path = *folder;
        return address;
    }

    if (url->hasQuery() || url->hasFragment() || !url->userInfo().empty())
    {
        return fail("source.url may only have a server, a port and a folder");
    }

    if (!plainServer(url->host()) || url->port() == 0)
    {
        return fail("source.url needs the server's name or IPv4 address");
    }

    address.m_server = url->host();
    address.m_kind = url->scheme() == "http" ? Kind::Http : url->scheme() == "https" ? Kind::Https : Kind::Gopher;
    address.m_port = url->port() > 0 ? url->port() : address.usualPort();

    const auto folder = folderOn(address.m_kind, url->path(), why);

    if (!folder)
    {
        return std::nullopt;
    }

    address.m_path = *folder;
    return address;
}

// The folder on a server, as it is asked for.
std::optional<std::string> Address::folderOn(Kind kind, std::string path, std::string* why)
{
    const auto fail = [why](const char* problem)
    {
        *why = problem;

        return std::nullopt;
    };

    if (Url::removeDotSegments(path) != path)
    {
        return fail("source.url must not have . or .. in it");
    }

    if (kind == Kind::Gopher && path.size() > 1)
    {
        // gopher://server/1/updates: a letter for the kind of thing, then the selector
        if (path.size() > 2 && path[2] != '/')
        {
            return fail("source.url needs a 1 before a gopher folder: gopher://server/1/updates");
        }

        path.erase(0, 2);
    }

    while (!path.empty() && path.back() == '/')
    {
        path.pop_back();
    }

    if (kind == Kind::Gopher)
    {
        path = Url::percentDecode(path);
    }

    const auto isUnusable = [](unsigned char c)
    {
        return c < 0x20 || c >= 0x7f;
    };

    if (path.size() > 500 || std::any_of(path.begin(), path.end(), isUnusable))
    {
        return fail("source.url has a folder this client cannot ask for");
    }

    return path;
}

std::optional<Address> Address::redirected(std::string_view location, std::string* why) const
{
    constexpr std::size_t kLongest = 4096; // some servers put a signature into it

    const auto fail = [why](std::string m)
    {
        *why = std::move(m);

        return std::nullopt;
    };

    const auto hop = base::Redirect::check(text(), text(), location.substr(0, kLongest + 1));

    if (!hop.allowed)
    {
        return fail(hop.reason);
    }

    const auto url = Url::parse(hop.target);

    if (!url || hop.target.size() > kLongest || !plainServer(url->host()) || !url->userInfo().empty() ||
        url->port() == 0)
    {
        return fail("that address cannot be used here");
    }

    if (!m_servers.empty() && std::find(m_servers.begin(), m_servers.end(), url->host()) == m_servers.end())
    {
        return fail("its grant does not allow " + url->host());
    }

    Address address = *this;
    address.m_kind = url->scheme() == "https" ? Kind::Https : Kind::Http;
    address.m_server = url->host();
    address.m_port = url->port() > 0 ? url->port() : address.usualPort();
    address.m_path = url->path() + (url->hasQuery() ? "?" + url->query() : std::string());

    const auto matches = [](unsigned char c)
    {
        return c <= 0x20 || c >= 0x7f;
    };

    if (std::any_of(address.m_path.begin(), address.m_path.end(), matches))
    {
        return fail("that address cannot be used here");
    }

    return address;
}

Address Address::on(const Address& other) const
{
    Address out = *this;
    out.m_server = other.m_server;
    out.m_port = other.m_port;

    return out;
}

Address Address::under(std::string_view name) const
{
    Address address = *this;
    address.m_file = true;

    if (m_kind == Kind::Folder)
    {
        address.m_path = m_paths.join(m_path, name);
    }
    else
    {
        address.m_path += "/" + (web() ? Url::percentEncode(name) : std::string(name));
    }

    return address;
}

Address Address::beside(std::string_view ending) const
{
    Address address = *this;
    address.m_path += ending;

    return address;
}

std::string Address::text() const
{
    if (m_kind == Kind::Folder)
    {
        return m_path;
    }

    const std::string port = m_port == usualPort() ? std::string() : ":" + std::to_string(m_port);

    if (web())
    {
        return (m_kind == Kind::Http ? "http://" : "https://") + m_server + port + m_path;
    }

    return "gopher://" + m_server + port + (m_file ? "/9" : "/1") + m_path; // 9: a file, 1: a folder
}

} // namespace updraft::legacy
