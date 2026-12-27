#include "updraft/agent/ProxySpec.h"

#include "updraft/base/Url.h"

namespace updraft::agent
{

std::optional<ProxySpec> ProxySpec::parse(const std::string& url, std::string* error)
{
    const auto fail = [&](const std::string& m) -> std::optional<ProxySpec>
    {
        if (error)
        {
            *error = m;
        }

        return std::nullopt;
    };

    const auto u = base::Url::parse(url);

    if (!u || u->host().empty())
    {
        return fail("proxy must look like http://host:port");
    }

    ProxySpec p;

    const std::string& scheme = u->scheme();
    if (scheme == "http" || scheme == "https")
    {
        p.type = Type::Http;
        p.port = scheme == "https" ? 443 : 3128;
    }
    else if (scheme == "socks5")
    {
        p.type = Type::Socks5;
        p.port = 1080;
    }
    else
    {
        return fail("unsupported proxy scheme '" + scheme + "' (use http, https or socks5)");
    }

    p.host = u->host();

    if (u->port() >= 0)
    {
        p.port = u->port();
    }

    const std::string& info = u->userInfo();
    const std::size_t colon = info.find(':');
    p.user = base::Url::percentDecode(info.substr(0, colon));

    if (colon != std::string::npos)
    {
        p.password = base::Url::percentDecode(info.substr(colon + 1));
    }

    return p;
}

} // namespace updraft::agent
