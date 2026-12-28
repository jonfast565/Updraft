#include "updraft/accounts/OidcProvider.h"

#include "OidcJson.h"
#include "updraft/accounts/IdToken.h"
#include "updraft/accounts/OidcDiscovery.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

namespace updraft::accounts
{

using base::Json;
using base::Url;

std::string OidcProvider::field(const std::string& name, const std::string& value)
{
    return name + "=" + Url::percentEncode(value);
}

std::optional<OidcDiscovery> OidcProvider::knownDiscovery() const
{
    std::lock_guard guard(m_lock);

    return m_discovery && m_now() - m_discoveredAt < kFresh ? m_discovery : std::nullopt;
}

std::optional<KeySet> OidcProvider::knownKeys(std::int64_t maxAge) const
{
    std::lock_guard guard(m_lock);

    return m_keys && m_now() - m_keysAt < maxAge ? m_keys : std::nullopt;
}

std::optional<OidcDiscovery> OidcProvider::discovery(std::string* why)
{
    std::lock_guard one(m_fetching);

    if (auto currentKnownDiscovery = knownDiscovery())
    {
        return currentKnownDiscovery;
    }

    io::HttpRequest request;
    request.url = m_config.issuer + (m_config.issuer.ends_with('/') ? "" : "/") + ".well-known/openid-configuration";

    request.setHeader("Accept", "application/json");

    const auto reply = m_fetch(std::move(request));

    if (reply.status != 200)
    {
        *why = "the provider cannot be reached";

        return std::nullopt;
    }

    auto discovery = OidcDiscovery::parse(reply.body, m_config.issuer, m_config.allowLoopbackHttp, why);
    std::lock_guard guard(m_lock);

    m_discovery = discovery;
    m_discoveredAt = m_now();
    return discovery;
}

std::optional<KeySet> OidcProvider::keys(std::string* why)
{
    const auto currentDiscovery = discovery(why);

    if (!currentDiscovery)
    {
        return std::nullopt;
    }

    std::lock_guard one(m_fetching);

    if (auto currentKnownKeys = knownKeys(kFresh))
    {
        return currentKnownKeys;
    }

    return fetchKeys(currentDiscovery->keys, why);
}

// A token named a key that is not in the set. How old the set is says nothing: a provider signs with a new key from one
// moment to the next.
// `asked` is false when it was asked for that only just now, and what is known may be too old to judge by.
std::optional<KeySet> OidcProvider::newKeys(bool* asked, std::string* why)
{
    const auto currentDiscovery = discovery(why);

    if (!currentDiscovery)
    {
        return std::nullopt;
    }

    std::lock_guard one(m_fetching);
    const std::int64_t now = m_now();

    *asked = !m_newKeysAt || now - *m_newKeysAt >= kKeyRetry;
    if (auto currentKnownKeys = knownKeys(kFresh); currentKnownKeys && !*asked)
    {
        return currentKnownKeys;
    }

    m_newKeysAt = now;
    return fetchKeys(currentDiscovery->keys, why);
}

// With m_fetching held.
std::optional<KeySet> OidcProvider::fetchKeys(const std::string& url, std::string* why)
{
    io::HttpRequest request;
    request.url = url;

    request.setHeader("Accept", "application/json");

    const auto reply = m_fetch(std::move(request));
    std::string bad;
    auto set = reply.status == 200 ? KeySet::parse(reply.body, &bad) : std::nullopt;

    if (!set)
    {
        *why = "the provider's keys cannot be read" + (bad.empty() ? std::string() : " (" + bad + ")");
    }

    std::lock_guard guard(m_lock);

    m_keys = set;
    m_keysAt = m_now();
    return set;
}

std::optional<std::string> OidcProvider::authorizeUrl(const Start& s, std::string* why)
{
    const auto currentDiscovery = discovery(why);

    if (!currentDiscovery)
    {
        return std::nullopt;
    }

    std::vector<std::string> scopes = m_config.scopes;

    if (scopes.empty())
    {
        scopes = { "openid", "profile", "email" };

        if (currentDiscovery->offlineAccess)
        {
            scopes.push_back("offline_access");
        }
    }

    std::string url =
        currentDiscovery->authorize + (currentDiscovery->authorize.find('?') == std::string::npos ? "?" : "&");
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
    io::HttpRequest request;
    request.method = "POST";
    request.url = url;

    request.setHeader("Content-Type", "application/x-www-form-urlencoded");
    request.setHeader("Accept", "application/json");

    const bool header = !m_config.clientSecret.empty() && !d.secretInBody;

    if (header)
    {
        request.setHeader("Authorization",
                          "Basic " + base::Crypto::toBase64(Url::percentEncode(m_config.clientId) + ":" +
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

    request.body = std::move(form);
    return request;
}

OidcProvider::Tokens OidcProvider::redeem(const std::string& code, const std::string& verifier,
                                          const std::string& redirect, const std::string& nonce)
{
    return exchange("grant_type=authorization_code&" + field("code", code) + "&" + field("redirect_uri", redirect) +
                        "&" + field("code_verifier", verifier),
                    nonce);
}

// The renewed token must be about the same person. One without an ID token proves too little about their groups:
// refused.
OidcProvider::Tokens OidcProvider::renew(const std::string& refreshToken, const std::string& subject)
{
    Tokens tokens = exchange("grant_type=refresh_token&" + field("refresh_token", refreshToken), std::nullopt);

    if (tokens.kind == Tokens::Kind::Ok && tokens.claims["sub"].asString() != subject)
    {
        return { Tokens::Kind::Refused, {}, std::move(tokens.refresh), "the renewed ID token is about someone else" };
    }

    return tokens;
}

OidcProvider::Tokens OidcProvider::exchange(std::string form, const std::optional<std::string>& nonce)
{
    std::string why;
    const auto currentDiscovery = discovery(&why);

    if (!currentDiscovery)
    {
        return { Tokens::Kind::Unavailable, {}, {}, why };
    }

    const auto reply = m_fetch(post(*currentDiscovery, currentDiscovery->token, std::move(form)));
    const auto parsed = Json::parse(reply.body, nullptr, OidcJson::kShallow);

    if (reply.status == 0 || reply.status >= 500 || !parsed || !parsed->isObject())
    {
        return { Tokens::Kind::Unavailable, {}, {}, "the provider gave no usable answer" };
    }

    if (reply.status != 200)
    {
        // the grant is dead (the person was disabled, signed out or has to act); anything else is about this server's
        // set-up
        const std::string& error = (*parsed)["error"].asString();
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

    const std::string& refresh = (*parsed)["refresh_token"].asString();
    Tokens tokens = check((*parsed)["id_token"].asString(), nonce);

    if (refresh.size() <= 16 * 1024)
    {
        tokens.refresh = refresh; // of a refused one too: it is given back
    }

    return tokens;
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

    auto verified = IdToken::verify(idToken, *set, expect);

    if (verified.unknownKey)
    {
        bool asked = false;

        set = newKeys(&asked, &why);

        if (!set)
        {
            return { Tokens::Kind::Unavailable, {}, {}, why };
        }

        verified = IdToken::verify(idToken, *set, expect);

        if (verified.unknownKey && !asked)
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

    if (!verified.claims)
    {
        return { Tokens::Kind::Refused, {}, {}, verified.why };
    }

    return { Tokens::Kind::Ok, std::move(*verified.claims), {}, {} };
}

void OidcProvider::revoke(const std::string& refreshToken)
{
    std::string why;
    const auto currentDiscovery = discovery(&why);
    if (currentDiscovery && !currentDiscovery->revoke.empty())
    {
        m_fetch(post(*currentDiscovery, currentDiscovery->revoke,
                     field("token", refreshToken) + "&token_type_hint=refresh_token"));
    }
}

std::string OidcProvider::signOutUrl() const
{
    std::lock_guard guard(m_lock);

    if (!m_discovery || m_discovery->endSession.empty())
    {
        return {};
    }

    return m_discovery->endSession + (m_discovery->endSession.find('?') == std::string::npos ? "?" : "&") +
           field("client_id", m_config.clientId);
}

} // namespace updraft::accounts
