#include "updraft/fleet/DesktopGrant.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Url.h"

#include <algorithm>

namespace updraft::fleet {

using base::Crypto;
using base::Json;

bool DesktopGrant::validSession(std::string_view s)
{
    return s.size() == 32 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::string DesktopGrant::newSession() { return Crypto::toHex(Crypto::randomBytes(16)); }

bool DesktopGrant::validRelay(std::string_view url)
{
    const auto u = url.size() <= 500 ? base::Url::parse(url) : std::nullopt;
    if (!u || u->host().empty() || !u->userInfo().empty() || u->hasQuery() || u->hasFragment()) return false;
    const bool loopback = u->host() == "127.0.0.1" || u->host() == "localhost" || u->host() == "[::1]";
    return u->scheme() == "wss" || (u->scheme() == "ws" && loopback);
}

bool DesktopGrant::read(const Json &o, DesktopGrant *out, std::string *why)
{
    const auto fail = [why](const char *text) {
        if (why) *why = text;
        return false;
    };
    if (!o.isObject()) return fail("desktop must be an object");
    for (const auto &[key, value] : o.object())
        if (key != "session" && key != "scope" && key != "minutes" && key != "key" && key != "relay") return fail("desktop has an unknown field");
    DesktopGrant g;
    g.session = o["session"].asString();
    if (!validSession(g.session)) return fail("desktop.session must be 32 lower-case hex digits");
    const std::string &scope = o["scope"].asString();
    if (scope != "view" && scope != "control") return fail("desktop.scope must be view or control");
    g.scope = scope == "control" ? Scope::Control : Scope::View;
    const auto minutes = o["minutes"].integer();
    if (!minutes || *minutes < 1 || *minutes > kMaxMinutes) return fail("desktop.minutes must be 1 to 480");
    g.minutes = int(*minutes);
    const auto key = Crypto::fromBase64(o["key"].asString(), 32);
    if (!key) return fail("desktop.key must be a base64 X25519 public key");
    g.viewerKey = *key;
    g.relay = o["relay"].asString();
    if (!validRelay(g.relay)) return fail("desktop.relay must be a wss address (or ws to this machine), without credentials");
    *out = std::move(g);
    return true;
}

Json DesktopGrant::toJson(const DesktopGrant &g)
{
    Json o;
    return o.set("session", g.session).set("scope", scopeName(g.scope)).set("minutes", g.minutes).set("key", Crypto::toBase64(g.viewerKey))
        .set("relay", g.relay);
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
        if (err) *err = "the machine's desktop key is damaged";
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

std::string MachineKey::transcript(std::string_view session, std::string_view viewerKey, std::string_view hostKey, std::string_view machineId)
{
    std::string t = "updraft-desk-handshake-v1\n";
    for (const std::string_view part : {session, viewerKey, hostKey, machineId}) {
        t += char(part.size());   // every part is shorter than 256 bytes; its length keeps two splits from reading alike
        t.append(part);
    }
    return t;
}

} // namespace updraft::fleet
