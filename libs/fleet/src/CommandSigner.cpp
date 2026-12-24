#include "updraft/fleet/CommandSigner.h"

#include "updraft/base/Crypto.h"

#include <algorithm>

namespace updraft::fleet {

using base::Crypto;

namespace {

VerifiedCommand refuse(std::string why, std::string code = {})
{
    VerifiedCommand v;
    v.error = std::move(why);
    v.code = std::move(code);
    return v;
}

std::string policyError(const Command &c, const CommandContext &ctx)
{
    if (ctx.now >= c.expires) return "command expired";
    if (ctx.now < c.issued - std::chrono::seconds(300)) return "command issued in the future";
    if (c.serial <= (c.cosign ? ctx.lastCosignedSerial : ctx.lastSerial)) return "command serial already seen";
    return {};
}

VerifiedCommand someoneElses()
{
    VerifiedCommand v;
    v.notForThisMachine = true;
    v.error = "not addressed to this machine";
    return v;
}

// The signatures of one envelope checked against the list, before anything in the payload is read.
class SignatureCheck {
public:
    SignatureCheck(const CommandEnvelope &env, const CommandKeys &keys)
    {
        std::vector<bool> signedIt(keys.keys().size(), false);
        for (const CommandSignature &s : env.signatures) {
            const std::size_t i = env.cosigned ? verifyNamed(env.payload, s, keys) : findSigner(env.payload, s, keys);
            if (i < signedIt.size()) signedIt[i] = true;   // a key counts once, however often it appears
        }
        for (std::size_t i = 0; i < signedIt.size(); ++i)
            if (signedIt[i]) valid.push_back(&keys.keys()[i]);
    }

    std::vector<const CommandKey *> valid;   // different keys with a good signature, in the list's order
    bool unlisted = false;                   // a signature names (or was made by) a key that is not in the list
    bool bad = false;                        // a listed key is named, but the signature is not its own

    // Why there are fewer good signatures than needed.
    VerifiedCommand shortfall() const
    {
        if (unlisted) return refuse("signed by a key this machine does not list", "unknown-key");
        if (bad) return refuse("signature verification failed", "bad-signature");
        return refuse("it needs a second signature from another key", "cosign-missing");
    }

private:
    static constexpr std::size_t kNone = std::size_t(-1);

    std::size_t verifyNamed(const std::string &payload, const CommandSignature &s, const CommandKeys &keys)
    {
        const CommandKey *k = keys.find(s.key);
        if (!k) { unlisted = true; return kNone; }
        if (!Crypto::verify(payload, s.signature, k->publicKey)) { bad = true; return kNone; }
        return std::size_t(k - keys.keys().data());
    }
    // The one-signature form names no key, so each is tried.
    std::size_t findSigner(const std::string &payload, const CommandSignature &s, const CommandKeys &keys)
    {
        for (std::size_t i = 0; i < keys.keys().size(); ++i)
            if (Crypto::verify(payload, s.signature, keys.keys()[i].publicKey)) return i;
        unlisted = true;
        return kNone;
    }
};

std::vector<Signer> namedKeys(const CommandEnvelope &env, const CommandKeys &keys, const SignatureCheck &sigs)
{
    std::vector<Signer> out;
    for (const CommandKey *k : sigs.valid) out.push_back({k->fingerprint(), k->label});
    for (const CommandSignature &s : env.signatures)
        if (!s.key.empty() && std::none_of(out.begin(), out.end(), [&](const Signer &o) { return o.fingerprint == s.key; })) out.push_back(keys.signer(s.key));
    return out;
}

// Whether the keys that signed may order this action, and are enough.
VerifiedCommand authorize(const Command &c, const CommandKeys &keys, const SignatureCheck &sigs)
{
    std::vector<const CommandKey *> able;
    bool notAllowed = false;
    for (const CommandKey *k : sigs.valid) {
        if (!k->allows(c.action)) { notAllowed = true; continue; }
        // an old key and the one after it are one person's: together they are one signature
        if (std::none_of(able.begin(), able.end(), [&](const CommandKey *o) { return o->who() == k->who(); })) able.push_back(k);
    }
    const std::size_t need = c.cosign ? 2 : 1;
    const std::string action = CommandCodec::actionName(c.action);
    if (able.size() < need && notAllowed) return refuse("a key that signed it may not sign " + action, "key-not-allowed");
    if (able.size() < need) return sigs.shortfall();
    if (!c.cosign && keys.needsCosign(c.action)) return refuse(action + " needs a second signature from another key", "cosign-missing");
    VerifiedCommand v;
    v.command = c;
    v.signedBy.listed = true;
    for (const CommandKey *k : able) v.signedBy.signers.push_back({k->fingerprint(), k->label});
    return v;
}

} // namespace

std::string CommandSigner::publicKeyOf(std::string_view secretKey)
{
    if (secretKey.size() != Crypto::kSecretKeyBytes) return {};
    return std::string(secretKey.substr(secretKey.size() - Crypto::kPublicKeyBytes));
}

std::optional<CommandSignature> CommandSigner::signPayload(std::string_view payload, std::string_view secretKey)
{
    const std::string publicKey = publicKeyOf(secretKey), sig = Crypto::sign(payload, secretKey);
    // a damaged key file can hold a public half that is not the secret half's: its signatures would name the wrong key
    if (sig.empty() || !Crypto::verify(payload, sig, publicKey)) return std::nullopt;
    return CommandSignature{KeyFingerprint::of(publicKey), sig};
}

std::string CommandSigner::sign(const Command &c, std::string_view secretKey)
{
    if (c.cosign) return {};
    CommandEnvelope env;
    env.payload = CommandCodec::encode(c);
    const std::string sig = Crypto::sign(env.payload, secretKey);
    if (sig.empty()) return {};
    env.signatures.push_back({{}, sig});
    return env.dump();
}

std::string CommandSigner::signFirst(Command c, std::string_view secretKey)
{
    c.cosign = true;
    CommandEnvelope env;
    env.cosigned = true;
    env.payload = CommandCodec::encode(c);
    const auto sig = signPayload(env.payload, secretKey);
    if (!sig) return {};
    env.signatures.push_back(*sig);
    return env.dump();
}

VerifiedCommand CommandVerifier::verify(std::string_view envelope, std::string_view publicKeyBase64, const CommandContext &ctx)
{
    const auto key = Crypto::fromBase64(publicKeyBase64, Crypto::kPublicKeyBytes);
    if (!key) return refuse("invalid public key");
    const auto env = CommandEnvelope::parse(envelope);
    if (!env) return refuse("malformed command envelope");
    if (env->cosigned) return refuse("it is signed by two operators, and this machine has no command_keys to check them against");
    if (!Crypto::verify(env->payload, env->signatures.front().signature, *key)) return refuse("signature verification failed");
    std::string why;
    const auto cmd = CommandCodec::decode(env->payload, &why);
    if (!cmd) return refuse(why);
    if (cmd->cosign) return refuse("it needs two signatures and carries one");
    if (std::string e = policyError(*cmd, ctx); !e.empty()) return refuse(e);
    if (!cmd->targets(ctx.machineId, ctx.hostGroups)) return someoneElses();
    VerifiedCommand v;
    v.command = cmd;
    v.signedBy.signers.push_back({KeyFingerprint::of(*key), {}});
    return v;
}

std::int64_t CommandVerifier::highestAllowedSerial(base::TimePoint now)
{
    return std::chrono::duration_cast<std::chrono::seconds>((now + kMaxSerialLead).time_since_epoch()).count();
}

VerifiedCommand CommandVerifier::verify(std::string_view envelope, const CommandKeys &keys, const CommandContext &ctx)
{
    const auto env = CommandEnvelope::parse(envelope);
    if (!env) return refuse("malformed command envelope");
    const SignatureCheck sigs(*env, keys);
    if (sigs.valid.empty()) {   // nobody listed vouches for the payload: it is not even read
        VerifiedCommand v = sigs.shortfall();
        v.refusedKeys = namedKeys(*env, keys, sigs);
        return v;
    }
    std::string why;
    const auto cmd = CommandCodec::decode(env->payload, &why);
    if (!cmd) return refuse(why);
    if (std::string e = policyError(*cmd, ctx); !e.empty()) return refuse(e);
    if (!cmd->targets(ctx.machineId, ctx.hostGroups)) return someoneElses();
    VerifiedCommand v;
    if (cmd->cosign != env->cosigned) v = refuse(cmd->cosign ? "it needs two signatures and carries one" : "two signatures on a command made for one", cmd->cosign ? "cosign-missing" : "bad-signature");
    else if (cmd->serial > highestAllowedSerial(ctx.now)) v = refuse("command serial is too far ahead of the clock", "serial-ahead");
    else v = authorize(*cmd, keys, sigs);
    if (v.command) return v;
    v.refusedId = cmd->id;
    v.refusedKeys = namedKeys(*env, keys, sigs);
    return v;
}

std::optional<Command> SentCommand::read(std::string_view envelope, std::string_view id, const std::vector<std::string> &keys, std::string *why)
{
    const auto refuse = [why](const char *text) { *why = text; return std::nullopt; };
    const auto e = CommandEnvelope::parse(envelope);
    if (!e) return refuse("The server's answer makes no sense.");
    const bool vouched = std::any_of(e->signatures.begin(), e->signatures.end(), [&](const CommandSignature &s) {
        return std::any_of(keys.begin(), keys.end(), [&](const std::string &k) { return Crypto::verify(e->payload, s.signature, k); });
    });
    if (!vouched) return refuse("It isn't signed with a key this computer knows.");
    std::string error;
    auto c = CommandCodec::decode(e->payload, &error);
    if (!c) { *why = error; return std::nullopt; }
    if (c->id != id) return refuse("The server gave back a different command.");
    return c;
}

} // namespace updraft::fleet
