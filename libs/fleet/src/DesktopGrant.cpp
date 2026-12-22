#include "updraft/fleet/DesktopGrant.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Url.h"

#include <algorithm>

namespace updraft::fleet {

using base::Crypto;
using base::Json;

bool SessionGrant::validSession(std::string_view s)
{
    return s.size() == 32 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::string SessionGrant::newSession() { return Crypto::toHex(Crypto::randomBytes(16)); }

bool SessionGrant::validRelay(std::string_view url)
{
    const auto u = url.size() <= 500 ? base::Url::parse(url) : std::nullopt;
    if (!u || u->host().empty() || !u->userInfo().empty() || u->hasQuery() || u->hasFragment()) return false;
    const bool loopback = u->host() == "127.0.0.1" || u->host() == "localhost" || u->host() == "[::1]";
    return u->scheme() == "wss" || (u->scheme() == "ws" && loopback);
}

bool SessionGrant::readCommon(const Json &o, const std::string &name, std::string_view extra, SessionGrant *out, std::string *why)
{
    const auto fail = [why, &name](const char *text) {
        if (why) *why = name + text;
        return false;
    };
    if (!o.isObject()) return fail(" must be an object");
    for (const auto &[key, value] : o.object())
        if (key != "session" && key != "minutes" && key != "key" && key != "relay" && (extra.empty() || key != extra)) return fail(" has an unknown field");
    out->session = o["session"].asString();
    if (!validSession(out->session)) return fail(".session must be 32 lower-case hex digits");
    const auto minutes = o["minutes"].integer();
    if (!minutes || *minutes < 1 || *minutes > kMaxMinutes) return fail(".minutes must be 1 to 480");
    out->minutes = int(*minutes);
    const auto key = Crypto::fromBase64(o["key"].asString(), 32);
    if (!key) return fail(".key must be a base64 X25519 public key");
    out->viewerKey = *key;
    out->relay = o["relay"].asString();
    return validRelay(out->relay) || fail(".relay must be a wss address (or ws to this machine), without credentials");
}

Json SessionGrant::commonJson(const SessionGrant &g)
{
    Json o;
    return o.set("session", g.session).set("minutes", g.minutes).set("key", Crypto::toBase64(g.viewerKey)).set("relay", g.relay);
}

bool DesktopGrant::read(const Json &o, DesktopGrant *out, std::string *why)
{
    DesktopGrant g;
    if (!readCommon(o, "desktop", "scope", &g, why)) return false;
    const std::string &scope = o["scope"].asString();
    if (scope != "view" && scope != "control") {
        if (why) *why = "desktop.scope must be view or control";
        return false;
    }
    g.scope = scope == "control" ? Scope::Control : Scope::View;
    *out = std::move(g);
    return true;
}

Json DesktopGrant::toJson(const DesktopGrant &g) { return commonJson(g).set("scope", scopeName(g.scope)); }

bool TerminalGrant::read(const Json &o, TerminalGrant *out, std::string *why)
{
    TerminalGrant g;
    if (!readCommon(o, "terminal", {}, &g, why)) return false;
    *out = std::move(g);
    return true;
}

// HMAC-SHA256 (RFC 2104) over the role and session, in hex.
std::string RelayTicket::make(std::string_view key, std::string_view role, std::string_view session)
{
    std::string block = key.size() > 64 ? Crypto::sha256(key) : std::string(key);
    block.resize(64, '\0');
    std::string inner = block, outer = block;
    for (char &c : inner) c = char(c ^ 0x36);
    for (char &c : outer) c = char(c ^ 0x5C);
    inner.append("updraft-desk-ticket-v1:").append(role).append(":").append(session);
    return Crypto::toHex(Crypto::sha256(outer + Crypto::sha256(inner)));
}

bool MachineKey::load(const std::string &file, std::string *err)
{
    if (!base::Fs::existsAny(file)) {
        const Crypto::KeyPair k = Crypto::generateKeyPair();
        if (!base::Fs::writeFileAtomic(file, Crypto::toBase64(k.secretKey) + "\n", base::Fs::Access::Private, err)) return false;
    }
    const auto text = base::Fs::readFile(file, 1024, err);
    if (!text) return false;
    const auto secret = Crypto::fromBase64(*text, Crypto::kSecretKeyBytes);
    if (!secret) {
        if (err) *err = "the machine's key is damaged";
        return false;
    }
    m_secret = *secret;
    m_public = m_secret.substr(32);   // libsodium keeps the public half behind the seed
    return true;
}

std::string MachineKey::sign(std::string_view transcript) const { return Crypto::sign(transcript, m_secret); }

std::string MachineKey::fingerprint(std::string_view publicKey)
{
    const std::string hex = Crypto::sha256Hex(publicKey).substr(0, 24);
    std::string out;
    for (std::size_t i = 0; i < hex.size(); i += 4) out += (i ? " " : "") + hex.substr(i, 4);
    return out;
}

std::string MachineKey::transcript(std::string_view session, std::string_view viewerKey, std::string_view hostKey, std::string_view machineId, Use use)
{
    std::string t = use == Use::Terminal ? "updraft-terminal-handshake-v1\n" : "updraft-desk-handshake-v1\n";
    for (const std::string_view part : {session, viewerKey, hostKey, machineId}) {
        t += char(part.size());   // every part is shorter than 256 bytes; its length keeps two splits from reading alike
        t.append(part);
    }
    return t;
}

} // namespace updraft::fleet
