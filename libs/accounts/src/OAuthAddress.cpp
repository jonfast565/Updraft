#include "updraft/accounts/OAuthAddress.h"

#include "updraft/base/Url.h"

namespace updraft::accounts
{

using base::Url;

std::string OAuthAddress::issuer(const std::string& url)
{
    const auto u = Url::parse(url);

    if (!u || !u->hasAuthority() || u->host().empty() || !u->userInfo().empty() || u->hasQuery() || u->hasFragment() ||
        (!u->path().empty() && u->path() != "/"))
    {
        return {};
    }

    const bool local = u->scheme() == "http" && (u->host() == "127.0.0.1" || u->host() == "localhost");

    if (u->scheme() != "https" && !local)
    {
        return {};
    }

    const int usual = local ? 80 : 443;
    return u->scheme() + "://" + u->host() +
           (u->effectivePort() == usual ? std::string() : ":" + std::to_string(u->effectivePort()));
}

bool OAuthAddress::isResource(const std::string& asked, const std::string& issuer)
{
    const auto u = Url::parse(asked);
    const auto mine = Url::parse(issuer);
    return u && mine && Url::sameOrigin(*u, *mine) && u->path() == "/mcp" && u->userInfo().empty() && !u->hasQuery() &&
           !u->hasFragment();
}

} // namespace updraft::accounts
