#include "updraft/accounts/OidcProvider.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

#include <algorithm>

namespace updraft::accounts
{

using base::Json;
using base::Url;

namespace
{

constexpr base::JsonParseOptions kShallow
{
    12,
    true
};

// Whether `list` (an optional array in the discovery document) names `v`; `def` when there is no list.
bool offers(const Json& list, std::string_view v, bool def)
{
    if (list.isNull())
    {
        return def;
    }

    return std::any_of(list.array().begin(), list.array().end(),
                       [&](const Json& e)
                       {
                           return e.asString() == v;
                       });
}

} // namespace

std::optional<OidcDiscovery> OidcDiscovery::parse(std::string_view json, const std::string& issuer, bool loopbackHttp,
                                                  std::string* why)
{
    const auto refuse = [why](const char* text)
    {
        *why = text;
        return std::nullopt;
    };

    const auto j = Json::parse(json, nullptr, kShallow);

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

std::string OidcProvider::field(const std::string& name, const std::string& value)
{
    return name + "=" + Url::percentEncode(value);
}

std::optional<OidcDiscovery> OidcProvider::knownDiscovery() const
{
    std::lock_guard g(m_lock);
    return m_discovery && m_now() - m_discoveredAt < kFresh ? m_discovery : std::nullopt;
}

std::optional<KeySet> OidcProvider::knownKeys(std::int64_t maxAge) const
{
    std::lock_guard g(m_lock);
    return m_keys && m_now() - m_keysAt < maxAge ? m_keys : std::nullopt;
}

std::optional<OidcDiscovery> OidcProvider::discovery(std::string* why)
{
    std::lock_guard one(m_fetching);

    if (auto d = knownDiscovery())
    {
        return d;
    }

    io::HttpRequest r;
    r.url = m_config.issuer + (m_config.issuer.ends_with('/') ? "" : "/") + ".well-known/openid-configuration";
    r.setHeader("Accept", "application/json");
    const auto reply = m_fetch(std::move(r));

    if (reply.status != 200)
    {
        *why = "the provider cannot be reached";
        return std::nullopt;
    }

    auto d = OidcDiscovery::parse(reply.body, m_config.issuer, m_config.allowLoopbackHttp, why);
    std::lock_guard g(m_lock);
    m_discovery = d;
    m_discoveredAt = m_now();
    return d;
}

std::optional<KeySet> OidcProvider::keys(std::string* why)
{
    const auto d = discovery(why);

    if (!d)
    {
        return std::nullopt;
    }

    std::lock_guard one(m_fetching);

    if (auto k = knownKeys(kFresh))
    {
        return k;
    }

    return fetchKeys(d->keys, why);
}

// A token named a key that is not in the set. How old the set is says nothing: a provider signs with a new key from one moment to the next.
// `asked` is false when it was asked for that only just now, and what is known may be too old to judge by.
std::optional<KeySet> OidcProvider::newKeys(bool* asked, std::string* why)
{
    const auto d = discovery(why);

    if (!d)
    {
        return std::nullopt;
    }

    std::lock_guard one(m_fetching);
    const std::int64_t now = m_now();

    *asked = !m_newKeysAt || now - *m_newKeysAt >= kKeyRetry;
    if (auto k = knownKeys(kFresh); k && !*asked)
    {
        return k;
    }

    m_newKeysAt = now;
    return fetchKeys(d->keys, why);
}

// With m_fetching held.
std::optional<KeySet> OidcProvider::fetchKeys(const std::string& url, std::string* why)
{
    io::HttpRequest r;
    r.url = url;
    r.setHeader("Accept", "application/json");
    const auto reply = m_fetch(std::move(r));
    std::string bad;
    auto set = reply.status == 200 ? KeySet::parse(reply.body, &bad) : std::nullopt;

    if (!set)
    {
        *why = "the provider's keys cannot be read" + (bad.empty() ? std::string() : " (" + bad + ")");
    }

    std::lock_guard g(m_lock);
    m_keys = set;
    m_keysAt = m_now();
    return set;
}

std::optional<std::string> OidcProvider::authorizeUrl(const Start& s, std::string* why)
{
    const auto d = discovery(why);

    if (!d)
    {
        return std::nullopt;
    }

    std::vector<std::string> scopes = m_config.scopes;

    if (scopes.empty())
    {
        scopes = { "openid", "profile", "email" };

        if (d->offlineAccess)
        {
            scopes.push_back("offline_access");
        }
    }

    std::string url = d->authorize + (d->authorize.find('?') == std::string::npos ? "?" : "&");
    url += "response_type=code&" + field("client_id", m_config.clientId) + "&" + field("redirect_uri", s.redirect) +
           "&" + field("scope", base::Text::join(scopes, " ")) + "&" + field("state", s.state) + "&" +
           field("nonce", s.nonce) + "&" + field("code_challenge", s.challenge) + "&code_challenge_method=S256";

    if (m_config.requestAmr)
    {
        url += "&" + field("claims", R"({"id_token":{"amr":{"essential":true}}})");
    }

    // Google gives a web client a refresh token only when asked so, and again only after asking the person.
    if (s.web && m_config.issuer == "https://accounts.google.com")
    {
        url += "&access_type=offline&prompt=consent";
    }

    return url;
}

io::HttpRequest OidcProvider::post(const OidcDiscovery& d, const std::string& url, std::string form) const
{
    io::HttpRequest r;
    r.method = "POST";
    r.url = url;
    r.setHeader("Content-Type", "application/x-www-form-urlencoded");
    r.setHeader("Accept", "application/json");
    const bool header = !m_config.clientSecret.empty() && !d.secretInBody;

    if (header)
    {
        r.setHeader("Authorization", "Basic " + base::Crypto::toBase64(Url::percentEncode(m_config.clientId) + ":" +
                                                                       Url::percentEncode(m_config.clientSecret)));
    }
    else
    {
        form += "&" + field("client_id", m_config.clientId);
    }

    if (!header && !m_config.clientSecret.empty())
    {
        form += "&" + field("client_secret", m_config.clientSecret);
    }

    r.body = std::move(form);
    return r;
}

OidcProvider::Tokens OidcProvider::redeem(const std::string& code, const std::string& verifier,
                                          const std::string& redirect, const std::string& nonce)
{
    return exchange("grant_type=authorization_code&" + field("code", code) + "&" + field("redirect_uri", redirect) +
                        "&" + field("code_verifier", verifier),
                    nonce);
}

// The renewed token must be about the same person. One without an ID token proves too little about their groups: refused.
OidcProvider::Tokens OidcProvider::renew(const std::string& refreshToken, const std::string& subject)
{
    Tokens t = exchange("grant_type=refresh_token&" + field("refresh_token", refreshToken), std::nullopt);

    if (t.kind == Tokens::Kind::Ok && t.claims["sub"].asString() != subject)
    {
        return { Tokens::Kind::Refused, {}, std::move(t.refresh), "the renewed ID token is about someone else" };
    }

    return t;
}

OidcProvider::Tokens OidcProvider::exchange(std::string form, const std::optional<std::string>& nonce)
{
    std::string why;
    const auto d = discovery(&why);

    if (!d)
    {
        return { Tokens::Kind::Unavailable, {}, {}, why };
    }

    const auto reply = m_fetch(post(*d, d->token, std::move(form)));
    const auto j = Json::parse(reply.body, nullptr, kShallow);

    if (reply.status == 0 || reply.status >= 500 || !j || !j->isObject())
    {
        return { Tokens::Kind::Unavailable, {}, {}, "the provider gave no usable answer" };
    }

    if (reply.status != 200)
    {
        // the grant is dead (the person was disabled, signed out or has to act); anything else is about this server's set-up
        const std::string& error = (*j)["error"].asString();
        const bool person = error == "invalid_grant" || error == "interaction_required" || error == "login_required" ||
                            error == "consent_required" || error == "access_denied";
        return person ? Tokens{ Tokens::Kind::Refused, {}, {}, "the provider refused the sign-in" }
                      : Tokens
                      {
                          Tokens::Kind::Unavailable,
                          {},
                          {},
                          "the provider did not accept this server; check the sso settings"
                      };
    }

    const std::string& refresh = (*j)["refresh_token"].asString();
    Tokens t = check((*j)["id_token"].asString(), nonce);

    if (refresh.size() <= 16 * 1024)
    {
        t.refresh = refresh; // of a refused one too: it is given back
    }

    return t;
}

OidcProvider::Tokens OidcProvider::check(const std::string& idToken, const std::optional<std::string>& nonce)
{
    if (idToken.empty())
    {
        return { Tokens::Kind::Refused, {}, {}, "the provider sent no ID token" };
    }

    std::string why;

    const IdToken::Expect expect
    {
        m_config.issuer,
        m_config.clientId,
        nonce,
        m_now()
    };

    auto set = keys(&why);

    if (!set)
    {
        return { Tokens::Kind::Unavailable, {}, {}, why };
    }

    auto r = IdToken::verify(idToken, *set, expect);

    if (r.unknownKey)
    {
        bool asked = false;
        set = newKeys(&asked, &why);

        if (!set)
        {
            return { Tokens::Kind::Unavailable, {}, {}, why };
        }

        r = IdToken::verify(idToken, *set, expect);

        if (r.unknownKey && !asked)
        {
            return
            {
                Tokens::Kind::Unavailable,
                {},
                {},
                "the provider changed its keys just now, try again in a minute"
            }; // no reason to end a session
        }
    }

    if (!r.claims)
    {
        return { Tokens::Kind::Refused, {}, {}, r.why };
    }

    return { Tokens::Kind::Ok, std::move(*r.claims), {}, {} };
}

void OidcProvider::revoke(const std::string& refreshToken)
{
    std::string why;
    const auto d = discovery(&why);
    if (d && !d->revoke.empty())
    {
        m_fetch(post(*d, d->revoke, field("token", refreshToken) + "&token_type_hint=refresh_token"));
    }
}

std::string OidcProvider::signOutUrl() const
{
    std::lock_guard g(m_lock);

    if (!m_discovery || m_discovery->endSession.empty())
    {
        return {};
    }

    return m_discovery->endSession + (m_discovery->endSession.find('?') == std::string::npos ? "?" : "&") +
           field("client_id", m_config.clientId);
}

} // namespace updraft::accounts
