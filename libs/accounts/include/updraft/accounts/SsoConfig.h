// +--------------------------------------------------------------------------------------------------+
// | File:        SsoConfig.h                                                                         |
// | Description: Sign-in through a company's OpenID Connect provider, as the server's owner sets it  |
// |              up ("sso" in the server's config file): "sso": {"name": "Example Corp",             |
// |              "public_url": "https://fleet.example.com:8444", "issuer":                           |
// |              "https://login.example.com", "client_id": "...", "client_secret": "...",            |
// |              "redirect_ports": [8765], "scopes": ["openid", ...], "groups_claim": "groups",      |
// |              "group_roles": {"it-admins": "admin"}, "email_domains": ["example.com"],            |
// |              "hosted_domains": ["example.com"], "default_role": "viewer",                        |
// |              "require_second_factor": true, "second_factor_values": ["mfa"], "request_amr":      |
// |              false, "session_minutes": 15}                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"
#include "updraft/accounts/Role.h"
#include "updraft/base/Json.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::accounts
{

// Sign-in through a company's OpenID Connect provider, as the server's owner sets it up ("sso" in the server's config
// file):
//
//   "sso": {"name": "Example Corp", "public_url": "https://fleet.example.com:8444", "issuer":
//   "https://login.example.com", "client_id": "...", "client_secret": "...",
//           "redirect_ports": [8765], "scopes": ["openid", ...], "groups_claim": "groups", "group_roles": {"it-admins":
//           "admin"},
//           "email_domains": ["example.com"], "hosted_domains": ["example.com"], "default_role": "viewer",
//           "require_second_factor": true, "second_factor_values": ["mfa"], "request_amr": false, "session_minutes":
//           15}
struct UPDRAFT_ACCOUNTS_EXPORT SsoConfig
{
    // the secret only where the provider wants one
    std::string name;
    std::string issuer;
    std::string clientId;
    std::string clientSecret;
    std::string publicUrl;           // the address people type for this fleet server; a sign-in is tied to it
    std::vector<int> redirectPorts;  // for providers that match the redirect's port; empty = any free one
    std::vector<std::string> scopes; // empty = openid profile email, and offline_access where offered
    std::string groupsClaim = "groups";
    std::map<std::string, Role> groupRoles;
    std::vector<std::string> emailDomains;  // when set: a verified address in one of them is needed
    std::vector<std::string> hostedDomains; // when set: Google's "hd" claim must name one of them
    std::optional<Role> defaultRole;        // for people the domains let in and no group matches; never admin
    bool requireSecondFactor = false;
    std::vector<std::string> secondFactorValues = { "mfa" }; // one of these in "amr", or as "acr"
    bool requestAmr = false;                                 // ask for the amr claim (Google sends it only then)
    int sessionMinutes = 15;        // how long a sign-in stands before the provider is asked again
    bool allowLoopbackHttp = false; // tests only: not a config key

    // Everything checked; false and *why for anything unknown, missing or unsafe.
    static bool parse(const base::Json& j, SsoConfig* out, std::string* why);

    struct Decision
    {
        std::optional<Role> role; // nullopt: no access
        std::string why;          // a fixed phrase, when not
    };

    // The role these (verified) claims open. No match is no access.
    Decision decide(const base::Json& claims) const;
    bool provesSecondFactor(const base::Json& claims) const;
    bool provesSecondFactor(const std::string& recorded) const; // what amrOf() kept of an earlier token

    static bool saysHow(const base::Json& claims) { return claims.contains("amr") || claims.contains("acr"); }

    std::string redirectPath() const; // "/callback/<tag of publicUrl>"
    std::string
    pageRedirect() const; // for the sign-in page of AI clients: "https://fleet.example.com:8444/oauth/company"
    static std::string amrOf(const base::Json& claims); // "pwd mfa", for people to read

    // https, a host, no user, query or fragment; http to loopback when `loopbackHttp`.
    static bool safeUrl(const std::string& url, bool loopbackHttp, bool allowQuery = false);

private:
    bool domainsLetIn(const base::Json& claims, std::string* why) const;
    static bool sharedTenant(const std::string& issuer);
};

} // namespace updraft::accounts
