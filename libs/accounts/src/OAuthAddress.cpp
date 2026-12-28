#include "updraft/accounts/OAuthAddress.h"

#include "updraft/base/Url.h"

namespace updraft::accounts
{

using base::Url;

std::string OAuthAddress::issuer(const std::string& url)
{
    const auto parsedUrl = Url::parse(url);

    if (!parsedUrl || !parsedUrl->hasAuthority() || parsedUrl->host().empty() || !parsedUrl->userInfo().empty() ||
        parsedUrl->hasQuery() || parsedUrl->hasFragment() || (!parsedUrl->path().empty() && parsedUrl->path() != "/"))
    {
        return {};
    }

    const bool local =
        parsedUrl->scheme() == "http" && (parsedUrl->host() == "127.0.0.1" || parsedUrl->host() == "localhost");

    if (parsedUrl->scheme() != "https" && !local)
    {
        return {};
    }

    const int usual = local ? 80 : 443;

    return parsedUrl->scheme() + "://" + parsedUrl->host() +
           (parsedUrl->effectivePort() == usual ? std::string() : ":" + std::to_string(parsedUrl->effectivePort()));
}

bool OAuthAddress::isResource(const std::string& asked, const std::string& issuer)
{
    const auto url = Url::parse(asked);
    const auto mine = Url::parse(issuer);

    return url && mine && Url::sameOrigin(*url, *mine) && url->path() == "/mcp" && url->userInfo().empty() &&
           !url->hasQuery() && !url->hasFragment();
}

} // namespace updraft::accounts
