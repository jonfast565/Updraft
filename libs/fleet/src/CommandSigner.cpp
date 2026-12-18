#include "updraft/fleet/CommandSigner.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"

namespace updraft::fleet {

using base::Crypto;

namespace {

VerifiedCommand refuse(std::string why)
{
    VerifiedCommand v;
    v.error = std::move(why);
    return v;
}

struct Envelope {
    std::string payload;
    std::string signature;
};

std::optional<Envelope> openEnvelope(std::string_view bytes)
{
    if (bytes.size() > CommandCodec::kMaxPayloadBytes * 2) return std::nullopt;
    const auto doc = base::Json::parse(bytes);
    if (!doc || !doc->isObject()) return std::nullopt;
    auto payload = Crypto::fromBase64Up((*doc)["payload"].asString(), CommandCodec::kMaxPayloadBytes);
    auto sig = Crypto::fromBase64((*doc)["signature"].asString(), Crypto::kSignatureBytes);
    if (!payload || !sig) return std::nullopt;
    return Envelope{std::move(*payload), std::move(*sig)};
}

std::string policyError(const Command &c, const CommandContext &ctx)
{
    if (ctx.now >= c.expires) return "command expired";
    if (ctx.now < c.issued - std::chrono::seconds(300)) return "command issued in the future";
    if (c.serial <= ctx.lastSerial) return "command serial already seen";
    return {};
}

} // namespace

std::string CommandSigner::sign(const Command &c, std::string_view secretKey)
{
    const std::string payload = CommandCodec::encode(c);
    const std::string sig = Crypto::sign(payload, secretKey);
    if (sig.empty()) return {};
    base::Json o;
    o.set("payload", Crypto::toBase64(payload)).set("signature", Crypto::toBase64(sig));
    return o.dump();
}

VerifiedCommand CommandVerifier::verify(std::string_view envelope, std::string_view publicKeyBase64, const CommandContext &ctx)
{
    const auto key = Crypto::fromBase64(publicKeyBase64, Crypto::kPublicKeyBytes);
    if (!key) return refuse("invalid public key");
    const auto env = openEnvelope(envelope);
    if (!env) return refuse("malformed command envelope");
    if (!Crypto::verify(env->payload, env->signature, *key)) return refuse("signature verification failed");
    std::string why;
    const auto cmd = CommandCodec::decode(env->payload, &why);
    if (!cmd) return refuse(why);
    if (std::string e = policyError(*cmd, ctx); !e.empty()) return refuse(e);
    VerifiedCommand v;
    if (!cmd->targets(ctx.machineId, ctx.hostGroups)) {
        v.notForThisMachine = true;
        v.error = "not addressed to this machine";
        return v;
    }
    v.command = cmd;
    return v;
}

} // namespace updraft::fleet
