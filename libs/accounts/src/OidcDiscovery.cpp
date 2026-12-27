#include "updraft/accounts/OidcDiscovery.h"

#include "OidcJson.h"
#include "updraft/accounts/SsoConfig.h"
#include "updraft/base/Json.h"

#include <algorithm>

namespace updraft::accounts
{

using base::Json;

// Whether `list` (an optional array in the discovery document) names `v`; `def` when there is no list.
bool OidcDiscovery::offers(const Json& list, std::string_view v, bool def)
{
    if (list.isNull())
    {
        return def;
    }

    const auto hasAsString = [&](const Json& e)
    {
        return e.asString() == v;
    };

    return std::any_of(list.array().begin(), list.array().end(), hasAsString);
}

std::optional<OidcDiscovery> OidcDiscovery::parse(std::string_view json, const std::string& issuer, bool loopbackHttp,
                                                  std::string* why)
{
    const auto refuse = [why](const char* text)
    {
        *why = text;
        return std::nullopt;
    };

    const auto j = Json::parse(json, nullptr, OidcJson::kShallow);

    if (!j || !j->isObject())
    {
        return refuse("the provider's discovery document is not JSON");
    }

    if ((*j)["issuer"].asString() != issuer)
    {
        return refuse("the provider's discovery document names another issuer");
    }

    OidcDiscovery d;
    d.authorize = (*j)["authorization_endpoint"].asString();
    d.token = (*j)["token_endpoint"].asString();
    d.keys = (*j)["jwks_uri"].asString();
    d.endSession = (*j)["end_session_endpoint"].asString();
    d.revoke = (*j)["revocation_endpoint"].asString();

    for (const std::string* u : { &d.authorize, &d.token, &d.keys })
    {
        if (!SsoConfig::safeUrl(*u, loopbackHttp, true))
        {
            return refuse("the provider's discovery document has an address that is not plain https");
        }
    }

    for (std::string* u : { &d.endSession, &d.revoke })
    {
        if (!SsoConfig::safeUrl(*u, loopbackHttp, true))
        {
            u->clear();
        }
    }

    if (!offers((*j)["response_types_supported"], "code", true))
    {
        return refuse("the provider does not offer the authorization code flow");
    }

    if (!offers((*j)["code_challenge_methods_supported"], "S256", true))
    {
        return refuse("the provider does not offer PKCE with S256");
    }

    d.offlineAccess = offers((*j)["scopes_supported"], "offline_access", false);
    d.secretInBody = offers((*j)["token_endpoint_auth_methods_supported"], "client_secret_post", false);
    return d;
}

} // namespace updraft::accounts
