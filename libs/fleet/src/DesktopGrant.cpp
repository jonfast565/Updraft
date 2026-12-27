#include "updraft/fleet/DesktopGrant.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Url.h"
#include "updraft/model/Signatures.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Crypto;
using base::Json;

bool SessionGrant::validSession(std::string_view s)
{
    return s.size() == 32 && std::all_of(s.begin(), s.end(),
                                         [](char c)
                                         {
                                             return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                                         });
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
    Json o;
    return o.set("session", g.session)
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

bool DesktopGrant::read(const Json& o, DesktopGrant* out, std::string* why)
{
    DesktopGrant g;

    if (!readCommon(o, "desktop", "scope", &g, why))
    {
        return false;
    }

    bool control = false;

    if (!readScope(o, "desktop", &control, why))
    {
        return false;
    }

    g.scope = control ? Scope::Control : Scope::View;
    *out = std::move(g);
    return true;
}

Json DesktopGrant::toJson(const DesktopGrant& g)
{
    return commonJson(g).set("scope", scopeName(g.scope));
}

bool TerminalGrant::read(const Json& o, TerminalGrant* out, std::string* why)
{
    TerminalGrant g;

    if (!readCommon(o, "terminal", {}, &g, why))
    {
        return false;
    }

    *out = std::move(g);
    return true;
}

bool ManageGrant::read(const Json& o, ManageGrant* out, std::string* why)
{
    ManageGrant g;

    if (!readCommon(o, "manage", "scope", &g, why) || !readScope(o, "manage", &g.control, why))
    {
        return false;
    }

    *out = std::move(g);
    return true;
}

// HMAC-SHA256 (RFC 2104) over the role and session, in hex.
std::string RelayTicket::make(std::string_view key, std::string_view role, std::string_view session)
{
    std::string block = key.size() > 64 ? Crypto::sha256(key) : std::string(key);
    block.resize(64, '\0');
    std::string inner = block, outer = block;

    for (char& c : inner)
    {
        c = char(c ^ 0x36);
    }

    for (char& c : outer)
    {
        c = char(c ^ 0x5C);
    }

    inner.append("updraft-desk-ticket-v1:").append(role).append(":").append(session);
    return Crypto::toHex(Crypto::sha256(outer + Crypto::sha256(inner)));
}

std::string SessionProof::text(std::string_view session, std::string_view viewerKey, std::string_view hostKey,
                               std::string_view machineId, Use use)
{
    static constexpr const char* kUses[] = { "desktop\n", "terminal\n", "manage\n" };
    std::string t = kUses[std::size_t(use)];

    for (const std::string_view part : { session, viewerKey, hostKey, machineId })
    {
        t += char(part.size()); // every part is shorter than 256 bytes; its length keeps two splits from reading alike
        t.append(part);
    }

    return t;
}

bool SessionProof::approvedBy(std::string_view machineKey, std::string_view signature, std::string_view text)
{
    return Signature{ KeyFingerprint::of(machineKey), std::string(signature) }.verify(DocumentKind::Session, text,
                                                                                      machineKey);
}

} // namespace updraft::fleet
