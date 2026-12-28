#include "updraft/accounts/IdToken.h"

#include "JwtJson.h"
#include "updraft/accounts/KeySet.h"
#include "updraft/base/Base64Url.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Text.h"

namespace updraft::accounts
{

using base::Base64Url;
using base::Json;

IdToken::Result IdToken::verify(std::string_view token, const KeySet& keys, const Expect& expect)
{
    if (token.size() > kMaxBytes)
    {
        return refuse("the ID token is too long");
    }

    const std::size_t found = token.find('.');
    const std::size_t b = found == std::string_view::npos ? found : token.find('.', found + 1);

    if (b == std::string_view::npos || token.find('.', b + 1) != std::string_view::npos)
    {
        return refuse("not a signed ID token");
    }

    const auto head = Base64Url::decode(token.substr(0, found), 4096);
    const auto signature = Base64Url::decode(token.substr(b + 1), 1024);
    const auto header = head ? Json::parse(*head, nullptr, JwtJson::kShallow) : std::nullopt;

    if (!header || !header->isObject() || !signature || signature->empty())
    {
        return refuse("not a signed ID token");
    }

    if (header->contains("crit"))
    {
        return refuse("the ID token needs an extension this server does not know");
    }

    const Json& kid = (*header)["kid"];

    if (!kid.isNull() && !kid.isString())
    {
        return refuse("not a signed ID token");
    }

    const tls::JwsKey* key = keys.find(kid.isNull() ? std::nullopt : std::optional(kid.asString()));
    const std::string& alg = (*header)["alg"].asString();

    if (alg != "RS256" && alg != "ES256")
    {
        return refuse("the ID token's algorithm is not allowed");
    }

    if (!key)
    {
        return refuse("the ID token is signed with an unknown key", true);
    }

    if (alg != key->algorithmName())
    {
        return refuse("the ID token's algorithm is not its key's");
    }

    if (!key->verify(token.substr(0, b), *signature))
    {
        return refuse("the ID token's signature is wrong");
    }

    const auto body = Base64Url::decode(token.substr(found + 1, b - found - 1), kMaxBytes);
    auto claims = body ? Json::parse(*body, nullptr, JwtJson::kShallow) : std::nullopt;

    if (!claims || !claims->isObject())
    {
        return refuse("the ID token's claims are not JSON");
    }

    if (std::string why = checkClaims(*claims, expect); !why.empty())
    {
        return refuse(std::move(why));
    }

    return { std::move(claims), {}, false };
}

std::string IdToken::checkClaims(const Json& c, const Expect& e)
{
    if (c["iss"].asString() != e.issuer)
    {
        return "the ID token is from another issuer";
    }

    if (std::string why = checkAudience(c, e.clientId); !why.empty())
    {
        return why;
    }

    if (std::string why = checkTimes(c, e); !why.empty())
    {
        return why;
    }

    if (e.nonce && (e.nonce->empty() || !base::Secret::equal(c["nonce"].asString(), *e.nonce)))
    {
        return "the ID token is not from this sign-in";
    }

    const std::string& sub = c["sub"].asString();

    const auto matches = [](char ch)
    {
        return ch >= 0x20 && ch < 0x7f;
    };

    const bool plain = std::ranges::all_of(sub, matches);
    if (sub.empty() || sub.size() > 255 || !plain)
    {
        return "the ID token does not say who it is about";
    }

    const std::string& tid = c["tid"].asString(); // Entra: the tenant is part of the issuer, so the two must agree
    if (!tid.empty() && e.issuer.starts_with("https://login.microsoftonline.") &&
        !base::Text::contains(e.issuer, "/" + tid + "/"))
    {
        return "the ID token is from another tenant";
    }

    return {};
}

// This server and nobody else: a token also meant for another client could have been taken from there.
std::string IdToken::checkAudience(const Json& c, const std::string& clientId)
{
    const Json& aud = c["aud"];
    const Json& azp = c["azp"];

    const bool ours =
        aud.asString() == clientId || (aud.isArray() && aud.size() == 1 && aud[std::size_t(0)].asString() == clientId);
    if (!ours)
    {
        return "the ID token is meant for another client";
    }

    if (!azp.isNull() && azp.asString() != clientId)
    {
        return "the ID token was issued to another client";
    }

    return {};
}

std::string IdToken::checkTimes(const Json& c, const Expect& e)
{
    const auto exp = c["exp"].integer();
    const auto iat = c["iat"].integer();

    if (!exp || !iat)
    {
        return "the ID token has no times";
    }

    if (e.now - e.skew >= *exp)
    {
        return "the ID token has expired";
    }

    if (*iat > e.now + e.skew)
    {
        return "the ID token has a future date";
    }

    if (!c["nbf"].isNull() && (!c["nbf"].integer() || *c["nbf"].integer() > e.now + e.skew))
    {
        return "the ID token is not valid yet";
    }

    return {};
}

} // namespace updraft::accounts
