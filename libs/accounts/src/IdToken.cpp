#include "updraft/accounts/IdToken.h"

#include "updraft/base/Secret.h"
#include "updraft/base/Text.h"
#include "updraft/base/TextCodec.h"

#include <algorithm>

namespace updraft::accounts
{

using base::Base64Url;
using base::Json;

namespace
{

constexpr base::JsonParseOptions kShallow
{
    12,
    true
};

bool contains(const Json& list, std::string_view v)
{
    return std::any_of(list.array().begin(), list.array().end(),
                       [&](const Json& e)
                       {
                           return e.asString() == v;
                       });
}

} // namespace

bool KeySet::addKey(const Json& k, std::vector<Entry>* out, std::string* why)
{
    const std::string &kty = k["kty"].asString(), &alg = k["alg"].asString();
    const bool rsa = kty == "RSA", ec = kty == "EC" && k["crv"].asString() == "P-256";

    const bool signs = (k["use"].isNull() || k["use"].asString() == "sig") &&
                       (k["key_ops"].isNull() || contains(k["key_ops"], "verify"));
    if ((!rsa && !ec) || !signs || !(alg.empty() || alg == (rsa ? "RS256" : "ES256")))
    {
        return true; // not for us
    }

    const auto a = Base64Url::decode(k[rsa ? "n" : "x"].asString(), 1024),
               b = Base64Url::decode(k[rsa ? "e" : "y"].asString(), 1024);

    if (!a || !b)
    {
        *why = "a key is not base64url";
        return false;
    }

    auto key = rsa ? tls::JwsKey::rsa(*a, *b, why) : tls::JwsKey::p256(*a, *b, why);

    if (!key)
    {
        return false;
    }

    const std::optional<std::string> kid = k["kid"].isString() ? std::optional(k["kid"].asString()) : std::nullopt;

    const bool twice = std::any_of(out->begin(), out->end(),
                                   [&](const Entry& e)
                                   {
                                       return kid && e.kid == kid;
                                   });
    if (twice)
    {
        *why = "two keys have the same id";
        return false;
    }

    out->push_back({ kid, std::move(*key) });
    return true;
}

std::optional<KeySet> KeySet::parse(std::string_view json, std::string* why)
{
    const auto j = Json::parse(json, nullptr, kShallow);

    if (!j || !(*j)["keys"].isArray() || (*j)["keys"].size() > 100)
    {
        *why = "not a key set";
        return std::nullopt;
    }

    KeySet set;

    for (const Json& k : (*j)["keys"].array())
    {
        if (!addKey(k, &set.m_keys, why))
        {
            return std::nullopt;
        }
    }

    if (!set.m_keys.empty())
    {
        return set;
    }

    *why = "no RS256 or ES256 signing key";
    return std::nullopt;
}

const tls::JwsKey* KeySet::find(const std::optional<std::string>& kid) const
{
    if (!kid)
    {
        return m_keys.size() == 1 ? &m_keys[0].key : nullptr;
    }

    for (const Entry& e : m_keys)
    {
        if (e.kid == kid)
        {
            return &e.key;
        }
    }

    return nullptr;
}

IdToken::Result IdToken::verify(std::string_view token, const KeySet& keys, const Expect& expect)
{
    if (token.size() > kMaxBytes)
    {
        return refuse("the ID token is too long");
    }

    const std::size_t a = token.find('.'), b = a == std::string_view::npos ? a : token.find('.', a + 1);

    if (b == std::string_view::npos || token.find('.', b + 1) != std::string_view::npos)
    {
        return refuse("not a signed ID token");
    }

    const auto head = Base64Url::decode(token.substr(0, a), 4096),
               signature = Base64Url::decode(token.substr(b + 1), 1024);
    const auto header = head ? Json::parse(*head, nullptr, kShallow) : std::nullopt;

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

    const auto body = Base64Url::decode(token.substr(a + 1, b - a - 1), kMaxBytes);
    auto claims = body ? Json::parse(*body, nullptr, kShallow) : std::nullopt;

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
    const bool plain = std::all_of(sub.begin(), sub.end(),
                                   [](char ch)
                                   {
                                       return ch >= 0x20 && ch < 0x7f;
                                   });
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
    const Json &aud = c["aud"], &azp = c["azp"];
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
    const auto exp = c["exp"].integer(), iat = c["iat"].integer();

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
