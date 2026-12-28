#include "updraft/accounts/KeySet.h"

#include "JwtJson.h"
#include "updraft/base/Base64Url.h"

namespace updraft::accounts
{

using base::Base64Url;
using base::Json;

bool KeySet::addKey(const Json& k, std::vector<Entry>* out, std::string* why)
{
    const std::string& kty = k["kty"].asString();
    const std::string& alg = k["alg"].asString();
    const bool rsa = kty == "RSA";

    const bool ec = kty == "EC" && k["crv"].asString() == "P-256";
    const bool signs = (k["use"].isNull() || k["use"].asString() == "sig") &&
                       (k["key_ops"].isNull() || JwtJson::contains(k["key_ops"], "verify"));
    if ((!rsa && !ec) || !signs || !(alg.empty() || alg == (rsa ? "RS256" : "ES256")))
    {
        return true; // not for us
    }

    const auto url = Base64Url::decode(k[rsa ? "n" : "x"].asString(), 1024);
    const auto decodedUrl = Base64Url::decode(k[rsa ? "e" : "y"].asString(), 1024);

    if (!url || !decodedUrl)
    {
        *why = "a key is not base64url";

        return false;
    }

    auto key = rsa ? tls::JwsKey::rsa(*url, *decodedUrl, why) : tls::JwsKey::p256(*url, *decodedUrl, why);

    if (!key)
    {
        return false;
    }

    const std::optional<std::string> kid = k["kid"].isString() ? std::optional(k["kid"].asString()) : std::nullopt;

    const auto matches = [&](const Entry& e)
    {
        return kid && e.kid == kid;
    };

    const bool twice = std::ranges::any_of(*out, matches);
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
    const auto parsed = Json::parse(json, nullptr, JwtJson::kShallow);

    if (!parsed || !(*parsed)["keys"].isArray() || (*parsed)["keys"].size() > 100)
    {
        *why = "not a key set";

        return std::nullopt;
    }

    KeySet set;

    for (const Json& k : (*parsed)["keys"].array())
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

} // namespace updraft::accounts
