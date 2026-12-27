// +--------------------------------------------------------------------------------------------------+
// | File:        OidcDiscovery.h                                                                     |
// | Description: What a provider says about itself (OpenID Connect Discovery), checked against the   |
// |              configured issuer.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/base/Json.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::accounts
{

// What a provider says about itself (OpenID Connect Discovery), checked against the configured issuer.
struct UPDRAFT_ACCOUNTS_EXPORT OidcDiscovery
{
    std::string authorize;
    std::string token;
    std::string keys;
    std::string endSession;
    std::string revoke;
    bool offlineAccess = false; // the offline_access scope is offered
    bool secretInBody = false;  // client_secret_post is offered; otherwise the Authorization header
    static std::optional<OidcDiscovery> parse(std::string_view json, const std::string& issuer, bool loopbackHttp,
                                              std::string* why);

    static bool offers(const base::Json& list, std::string_view v, bool def);
};

} // namespace updraft::accounts
