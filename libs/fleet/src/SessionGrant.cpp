#include "updraft/fleet/SessionGrant.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Url.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Crypto;
using base::Json;

bool SessionGrant::validSession(std::string_view s)
{
    const auto matches = [](char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    };

    return s.size() == 32 && std::all_of(s.begin(), s.end(), matches);
}

bool SessionGrant::validRelay(std::string_view url)
{
    const auto u = url.size() <= 500 ? base::Url::parse(url) : std::nullopt;

    if (!u || u->host().empty() || !u->userInfo().empty() || u->hasQuery() || u->hasFragment())
    {
        return false;
    }

    const bool loopback = u->host() == "127.0.0.1" || u->host() == "localhost" || u->host() == "[::1]";

    return u->scheme() == "wss" || (u->scheme() == "ws" && loopback);
}

bool SessionGrant::readCommon(const Json& o, const std::string& name, std::string_view extra, SessionGrant* out,
                              std::string* why)
{
    const auto fail = [why, &name](const char* text)
    {
        if (why)
        {
            *why = name + text;
        }

        return false;
    };

    if (!o.isObject())
    {
        return fail(" must be an object");
    }

    for (const auto& [key, value] : o.object())
    {
        if (key != "session" && key != "minutes" && key != "key" && key != "relay" && (extra.empty() || key != extra))
        {
            return fail(" has an unknown field");
        }
    }

    out->session = o["session"].asString();

    if (!validSession(out->session))
    {
        return fail(".session must be 32 lower-case hex digits");
    }

    const auto minutes = o["minutes"].integer();

    if (!minutes || *minutes < 1 || *minutes > kMaxMinutes)
    {
        return fail(".minutes must be 1 or more, and at most ten years");
    }

    out->minutes = int(*minutes);

    const auto key = Crypto::fromBase64(o["key"].asString(), 32);

    if (!key)
    {
        return fail(".key must be a base64 X25519 public key");
    }

    out->viewerKey = *key;
    out->relay = o["relay"].asString();
    return validRelay(out->relay) || fail(".relay must be a wss address (or ws to this machine), without credentials");
}

Json SessionGrant::commonJson(const SessionGrant& g)
{
    Json json;

    return json.set("session", g.session)
        .set("minutes", g.minutes)
        .set("key", Crypto::toBase64(g.viewerKey))
        .set("relay", g.relay);
}

bool SessionGrant::readScope(const Json& o, const std::string& name, bool* control, std::string* why)
{
    const std::string& scope = o["scope"].asString();
    *control = scope == "control";
    if (*control || scope == "view")
    {
        return true;
    }

    if (why)
    {
        *why = name + ".scope must be view or control";
    }

    return false;
}

} // namespace updraft::fleet
