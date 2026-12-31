#include "updraft/agent_config/ProxySpec.h"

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

    const auto parsedUrl = base::Url::parse(url);

    if (!parsedUrl || parsedUrl->host().empty())
    {
        return fail("proxy must look like http://host:port");
    }

    ProxySpec spec;

    const std::string& scheme = parsedUrl->scheme();
    if (scheme == "http" || scheme == "https")
    {
        spec.type = Type::Http;
        spec.port = scheme == "https" ? 443 : 3128;
    }
    else if (scheme == "socks5")
    {
        spec.type = Type::Socks5;
        spec.port = 1080;
    }
    else
    {
        return fail("unsupported proxy scheme '" + scheme + "' (use http, https or socks5)");
    }

    spec.host = parsedUrl->host();

    if (parsedUrl->port() >= 0)
    {
        spec.port = parsedUrl->port();
    }

    const std::string& info = parsedUrl->userInfo();
    const std::size_t colon = info.find(':');

    spec.user = base::Url::percentDecode(info.substr(0, colon));

    if (colon != std::string::npos)
    {
        spec.password = base::Url::percentDecode(info.substr(colon + 1));
    }

    return spec;
}

} // namespace updraft::agent
