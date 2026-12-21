#include "updraft/fleet/CommandEnvelope.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandKeys.h"

#include <set>

namespace updraft::fleet {

using base::Crypto;
using base::Json;

namespace {

std::optional<CommandSignature> readEntry(const Json &e)
{
    if (!e.isObject() || e.size() != 2 || !KeyFingerprint::valid(e["key"].asString())) return std::nullopt;
    auto raw = Crypto::fromBase64(e["signature"].asString(), Crypto::kSignatureBytes);
    if (!raw) return std::nullopt;
    return CommandSignature{e["key"].asString(), std::move(*raw)};
}

} // namespace

std::optional<CommandEnvelope> CommandEnvelope::parse(std::string_view json)
{
    if (json.size() > CommandCodec::kMaxPayloadBytes * 2) return std::nullopt;
    const auto doc = Json::parse(json);
    if (!doc || !doc->isObject()) return std::nullopt;
    auto payload = Crypto::fromBase64Up((*doc)["payload"].asString(), CommandCodec::kMaxPayloadBytes);
    if (!payload) return std::nullopt;
    CommandEnvelope out;
    out.payload = std::move(*payload);
    out.cosigned = doc->contains("signatures");
    if (!out.cosigned) {
        auto raw = Crypto::fromBase64((*doc)["signature"].asString(), Crypto::kSignatureBytes);
        if (!raw) return std::nullopt;
        out.signatures.push_back({{}, std::move(*raw)});
        return out;
    }
    const Json &list = (*doc)["signatures"];
    if (doc->size() != 2 || !list.isArray() || list.size() < 1 || list.size() > kMaxSignatures) return std::nullopt;
    for (const Json &e : list.array()) {
        auto entry = readEntry(e);
        if (!entry) return std::nullopt;
        out.signatures.push_back(std::move(*entry));
    }
    return out;
}

std::string CommandEnvelope::dump() const
{
    Json o;
    o.set("payload", Crypto::toBase64(payload));
    if (!cosigned) return signatures.empty() ? std::string() : o.set("signature", Crypto::toBase64(signatures.front().signature)).dump();
    Json list = Json::Array{};
    for (const CommandSignature &s : signatures) list.push(Json().set("key", s.key).set("signature", Crypto::toBase64(s.signature)));
    return o.set("signatures", std::move(list)).dump();
}

std::size_t CommandEnvelope::distinctKeys() const
{
    std::set<std::string> keys;
    for (const CommandSignature &s : signatures) keys.insert(s.key);
    return keys.size();
}

} // namespace updraft::fleet
