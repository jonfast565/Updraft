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

VerifiedCommand someoneElses()
{
    VerifiedCommand v;
    v.notForThisMachine = true;
    v.error = "not addressed to this machine";
    return v;
}

std::string policyError(const Command &c, const CommandContext &ctx)
{
    if (ctx.now >= c.expires) return "command expired";
    if (ctx.now < c.issued - std::chrono::seconds(300)) return "command issued in the future";
    const Serials &used = c.cosign ? ctx.cosignedSerials : ctx.serials;
    const auto last = used.find(c.account);
    return last != used.end() && c.serial <= last->second ? "command serial already seen" : std::string();
}

std::vector<Signer> namedKeys(const CommandEnvelope &env, const Trust &trust)
{
    std::vector<Signer> out;
    for (const Signature &s : env.signatures) out.push_back(Signer::of(trust, s.key));
    return out;
}

Signer signerOf(const Account &a, const CommandEnvelope &env)
{
    for (const Signature &s : env.signatures)
        if (std::any_of(a.certificates.begin(), a.certificates.end(), [&](const AccountCertificate &c) { return c.fingerprint() == s.key; })) return {a.id, a.label, s.key};
    return {a.id, a.label, {}};
}

// Whether the accounts that signed may order this action on this machine, and are enough. One that may not counts for nothing; the one
// that asks for it has to be among those that may.
VerifiedCommand authorize(const Command &c, const CommandEnvelope &env, const Trust &trust, const std::vector<const Account *> &signers, const std::string &machineId)
{
    if (std::none_of(signers.begin(), signers.end(), [&](const Account *a) { return a->id == c.account; })) return refuse("it names " + c.account + ", who did not sign it", "bad-signature");
    const std::string action = CommandCodec::actionName(c.action);
    const Account *unable = nullptr;
    VerifiedCommand v;
    for (const Account *a : signers) {
        if (Rights::may(*a, c.action) && a->covers(machineId)) v.signedBy.signers.push_back(signerOf(*a, env));
        else if (!unable || a->id == c.account) unable = a;
    }
    const std::size_t able = v.signedBy.signers.size(), need = c.cosign ? 2 : 1;
    if (unable && (unable->id == c.account || able < need))
        return refuse(unable->name() + " may not sign " + action + (unable->covers(machineId) ? "" : " for this machine"), "not-allowed");
    if (able < need || (!c.cosign && Rights::needsTwo(trust, c.action))) return refuse(action + " needs a second signature from another person", "cosign-missing");
    v.command = c;
    return v;
}

} // namespace

std::string CommandSigner::publicKeyOf(std::string_view secretKey)
{
    if (secretKey.size() != Crypto::kSecretKeyBytes) return {};
    return std::string(secretKey.substr(secretKey.size() - Crypto::kPublicKeyBytes));
}

std::optional<Signature> CommandSigner::signPayload(std::string_view payload, std::string_view secretKey) { return Signature::make(DocumentKind::Command, payload, secretKey); }

std::string CommandSigner::envelope(const Command &c, std::string_view secretKey)
{
    if (!Account::validId(c.account)) return {};
    const std::string payload = CommandCodec::encode(c);
    const auto s = signPayload(payload, secretKey);
    return s ? CommandEnvelope{payload, {*s}}.dump() : std::string();
}

std::string CommandSigner::sign(const Command &c, std::string_view secretKey) { return c.cosign ? std::string() : envelope(c, secretKey); }

std::string CommandSigner::signFirst(Command c, std::string_view secretKey)
{
    c.cosign = true;
    return envelope(c, secretKey);
}

std::int64_t CommandVerifier::highestAllowedSerial(base::TimePoint now)
{
    return std::chrono::duration_cast<std::chrono::seconds>((now + kMaxSerialLead).time_since_epoch()).count();
}

VerifiedCommand CommandVerifier::verify(std::string_view envelope, const Trust &trust, const CommandContext &ctx)
{
    const auto env = CommandEnvelope::parse(envelope);
    if (!env) return refuse("malformed command envelope");
    const Trust::Verdict who = trust.signersOf(DocumentKind::Command, env->payload, env->signatures, ctx.now);
    if (!who.ok()) {   // nobody vouches for the payload: it is not even read
        VerifiedCommand v = refuse(who.error, who.code);
        v.refusedKeys = namedKeys(*env, trust);
        return v;
    }
    std::string why;
    const auto cmd = CommandCodec::decode(env->payload, &why);
    if (!cmd) return refuse(why);
    if (std::string e = policyError(*cmd, ctx); !e.empty()) return refuse(e);
    if (!cmd->targets(ctx.machineId, ctx.hostGroups)) return someoneElses();
    VerifiedCommand v = cmd->serial > highestAllowedSerial(ctx.now) ? refuse("command serial is too far ahead of the clock", "serial-ahead")
                                                                   : authorize(*cmd, *env, trust, who.signers, ctx.machineId);
    if (v.command) return v;
    v.refusedId = cmd->id;
    v.refusedKeys = namedKeys(*env, trust);
    return v;
}

std::optional<Command> SentCommand::read(std::string_view envelope, std::string_view id, const Trust &trust, base::TimePoint now, std::string *why)
{
    const auto refuse = [why](const char *text) { *why = text; return std::nullopt; };
    const auto e = CommandEnvelope::parse(envelope);
    if (!e) return refuse("The server's answer makes no sense.");
    if (!trust.signersOf(DocumentKind::Command, e->payload, e->signatures, now).ok()) return refuse("It isn't signed by anybody in the trust file.");
    std::string error;
    auto c = CommandCodec::decode(e->payload, &error);
    if (!c) { *why = error; return std::nullopt; }
    if (c->id != id) return refuse("The server gave back a different command.");
    return c;
}

} // namespace updraft::fleet
